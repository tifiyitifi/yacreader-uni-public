#include "ocr_block_geometry.h"

#include <QImage>
#include <QRect>
#include <QTest>

using namespace Ocr;

namespace {

// A block whose bounds are exactly `rect`.
Block blockAt(const QRectF &rect)
{
    Block block;
    block.box = { rect.topLeft(), rect.topRight(), rect.bottomRight(), rect.bottomLeft() };
    block.text = QStringLiteral("line");
    block.score = 0.9;
    return block;
}

// The full page picture, in the orientation on screen: every pixel says where
// it is, so a mapped point can be checked against the picture it lands on.
QImage coordinateImage(const QSize &size)
{
    QImage image(size, QImage::Format_RGB32);
    for (int y = 0; y < size.height(); ++y) {
        for (int x = 0; x < size.width(); ++x) {
            image.setPixel(x, y, qRgb(x, y, 0));
        }
    }
    return image;
}

} // namespace

class OcrBlockGeometryTest : public QObject
{
    Q_OBJECT

private slots:
    void aCropMapsBackOntoTheDisplayedPage_data();
    void aCropMapsBackOntoTheDisplayedPage();
    void theMappingRoundTripsThroughAQuarterTurn();
    void theOutlineFollowsTheZoom();
    void theSameSelectionKeepsEveryBlock();
    void theTextInsideASmallerSelectionIsKeptWithoutRecognition();
    void aLineCutByTheNewEdgeIsRecognizedAgain();
    void aSelectionOutsideTheRecognizedAreaIsNotReused();
    void aBlockOutsideTheSelectionIsDropped();
};

void OcrBlockGeometryTest::aCropMapsBackOntoTheDisplayedPage_data()
{
    QTest::addColumn<QString>("turn");

    QTest::newRow("upright") << QStringLiteral("none");
    QTest::newRow("quarter turn") << QStringLiteral("right");
    QTest::newRow("half turn") << QStringLiteral("half");
    QTest::newRow("three quarter turn") << QStringLiteral("left");
    QTest::newRow("mirror") << QStringLiteral("mirror");
    QTest::newRow("turn and mirror") << QStringLiteral("right-mirror");
}

void OcrBlockGeometryTest::aCropMapsBackOntoTheDisplayedPage()
{
    QFETCH(QString, turn);

    QTransform display;
    if (turn == QStringLiteral("right")) {
        display.rotate(90);
    } else if (turn == QStringLiteral("half")) {
        display.rotate(180);
    } else if (turn == QStringLiteral("left")) {
        display.rotate(270);
    } else if (turn == QStringLiteral("mirror")) {
        display.scale(-1, 1);
    } else if (turn == QStringLiteral("right-mirror")) {
        display.rotate(90);
        display.scale(-1, 1);
    }

    const QImage page = coordinateImage(QSize(120, 80));
    const QRect crop(10, 20, 50, 40);
    const QImage uprightCrop = page.copy(crop).transformed(display.inverted());

    CropMapping mapping;
    mapping.displayedCrop = crop;
    mapping.cropSize = uprightCrop.size();
    mapping.display = display;
    QVERIFY(mapping.isValid());

    // Every sampled point of the upright crop has to land on the page pixel it
    // came from, whatever the turn did to its coordinates.
    const QPoint samples[] = {
        QPoint(5, 5),
        QPoint(uprightCrop.width() / 2, uprightCrop.height() / 2),
        QPoint(uprightCrop.width() - 6, uprightCrop.height() - 6)
    };
    for (const QPoint &sample : samples) {
        const QRectF mapped = mapping.cropToDisplayed(QRectF(QPointF(sample), QSizeF(1, 1)));
        const QPoint landed = mapped.topLeft().toPoint();
        QVERIFY2(page.rect().contains(landed),
                 qPrintable(QStringLiteral("%1 landed outside the page").arg(turn)));
        QCOMPARE(page.pixel(landed), uprightCrop.pixel(sample));
    }
}

void OcrBlockGeometryTest::theMappingRoundTripsThroughAQuarterTurn()
{
    CropMapping mapping;
    mapping.displayedCrop = QRect(10, 20, 50, 40);
    mapping.cropSize = QSize(40, 50);
    mapping.display.rotate(90);

    const QRectF rect(3, 7, 19, 23);
    const QRectF roundTrip = mapping.displayedToCrop(mapping.cropToDisplayed(rect));
    QCOMPARE(qRound(roundTrip.x()), rect.toRect().x());
    QCOMPARE(qRound(roundTrip.y()), rect.toRect().y());
    QCOMPARE(qRound(roundTrip.width()), rect.toRect().width());
    QCOMPARE(qRound(roundTrip.height()), rect.toRect().height());
}

void OcrBlockGeometryTest::theOutlineFollowsTheZoom()
{
    const QRect content(30, 40, 400, 300);
    const QSize image(200, 150); // the page is shown at twice its size

    const QRectF mapped = displayedToViewport(QRectF(10, 10, 20, 20), content, image);
    QCOMPARE(mapped, QRectF(50, 60, 40, 40));

    // A zoomed page keeps the picture's shape, so the scale is the same on both
    // axes and an empty picture has nothing to map.
    QCOMPARE(displayedToViewport(QRectF(), content, image), QRectF());
    QCOMPARE(displayedToViewport(QRectF(1, 1, 2, 2), QRect(), image), QRectF());
}

void OcrBlockGeometryTest::theSameSelectionKeepsEveryBlock()
{
    CropMapping mapping;
    mapping.displayedCrop = QRect(0, 0, 200, 200);
    mapping.cropSize = QSize(200, 200);

    const QVector<Block> blocks = { blockAt(QRectF(10, 10, 50, 20)),
                                    blockAt(QRectF(100, 100, 30, 20)) };
    QVector<Block> kept;
    QCOMPARE(reuseRecognizedBlocks(mapping, blocks, QRect(0, 0, 200, 200), &kept), Reuse::Kept);
    QCOMPARE(kept.size(), blocks.size());
    QCOMPARE(kept[0].text, blocks[0].text);
}

void OcrBlockGeometryTest::theTextInsideASmallerSelectionIsKeptWithoutRecognition()
{
    CropMapping mapping;
    mapping.displayedCrop = QRect(0, 0, 200, 200);
    mapping.cropSize = QSize(200, 200);

    const QVector<Block> blocks = { blockAt(QRectF(10, 10, 50, 20)),
                                    blockAt(QRectF(100, 100, 30, 20)) };
    QVector<Block> kept;
    QCOMPARE(reuseRecognizedBlocks(mapping, blocks, QRect(5, 5, 150, 150), &kept), Reuse::Kept);
    QCOMPARE(kept.size(), 2);
}

void OcrBlockGeometryTest::aLineCutByTheNewEdgeIsRecognizedAgain()
{
    CropMapping mapping;
    mapping.displayedCrop = QRect(0, 0, 200, 200);
    mapping.cropSize = QSize(200, 200);

    // The second line runs from x=100 to x=160, the new edge is at x=130: half
    // of it would be kept as a whole line.
    const QVector<Block> blocks = { blockAt(QRectF(10, 10, 50, 20)),
                                    blockAt(QRectF(100, 100, 60, 20)) };
    QVector<Block> kept;
    QCOMPARE(reuseRecognizedBlocks(mapping, blocks, QRect(0, 0, 130, 200), &kept), Reuse::None);
    QVERIFY(kept.isEmpty());
}

void OcrBlockGeometryTest::aSelectionOutsideTheRecognizedAreaIsNotReused()
{
    CropMapping mapping;
    mapping.displayedCrop = QRect(0, 0, 200, 200);
    mapping.cropSize = QSize(200, 200);

    QVector<Block> kept;
    QCOMPARE(reuseRecognizedBlocks(mapping, { }, QRect(150, 150, 100, 100), &kept), Reuse::None);
    QCOMPARE(reuseRecognizedBlocks(CropMapping(), { }, QRect(0, 0, 10, 10), &kept), Reuse::None);
}

void OcrBlockGeometryTest::aBlockOutsideTheSelectionIsDropped()
{
    CropMapping mapping;
    mapping.displayedCrop = QRect(0, 0, 200, 200);
    mapping.cropSize = QSize(200, 200);

    const QVector<Block> blocks = { blockAt(QRectF(10, 10, 50, 20)),
                                    blockAt(QRectF(150, 150, 30, 20)) };
    QVector<Block> kept;
    QCOMPARE(reuseRecognizedBlocks(mapping, blocks, QRect(0, 0, 120, 120), &kept), Reuse::Kept);
    QCOMPARE(kept.size(), 1);
    QCOMPARE(kept.first().bounds(), QRectF(10, 10, 50, 20));
}

QTEST_MAIN(OcrBlockGeometryTest)
#include "main.moc"

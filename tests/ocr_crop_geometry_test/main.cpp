#include "ocr_crop_geometry.h"

#include <QRect>
#include <QTest>

using namespace Ocr;

class OcrCropGeometryTest : public QObject
{
    Q_OBJECT

private slots:
    void cornersWinOverEdges();
    void edgesAndInsideAreHit();
    void outsideAndEmptyRectFindNothing();
    void moveTranslatesAndClampsToBounds();
    void leftAndRightResizeKeepTheOppositeEdge();
    void topAndBottomResizeKeepTheOppositeEdge();
    void cornerResizeChangesBothAxes();
    void resizeStopsAtTheMinimumSize();
    void resizeClampsToBounds();
};

void OcrCropGeometryTest::cornersWinOverEdges()
{
    const QRect rect(10, 10, 100, 100); // left 10, right 109

    QCOMPARE(cropHandleAt(rect, QPoint(10, 10)), CropHandle::TopLeft);
    QCOMPARE(cropHandleAt(rect, QPoint(109, 10)), CropHandle::TopRight);
    QCOMPARE(cropHandleAt(rect, QPoint(10, 109)), CropHandle::BottomLeft);
    QCOMPARE(cropHandleAt(rect, QPoint(109, 109)), CropHandle::BottomRight);

    // Within the corner margin, even though it is also inside the top band.
    QCOMPARE(cropHandleAt(rect, QPoint(15, 14)), CropHandle::TopLeft);
    // Past the margin on both axes it is just the inside.
    QCOMPARE(cropHandleAt(rect, QPoint(20, 20)), CropHandle::Inside);
}

void OcrCropGeometryTest::edgesAndInsideAreHit()
{
    const QRect rect(10, 10, 100, 100);

    QCOMPARE(cropHandleAt(rect, QPoint(60, 10)), CropHandle::Top);
    QCOMPARE(cropHandleAt(rect, QPoint(60, 109)), CropHandle::Bottom);
    QCOMPARE(cropHandleAt(rect, QPoint(10, 60)), CropHandle::Left);
    QCOMPARE(cropHandleAt(rect, QPoint(109, 60)), CropHandle::Right);
    QCOMPARE(cropHandleAt(rect, QPoint(60, 60)), CropHandle::Inside);
}

void OcrCropGeometryTest::outsideAndEmptyRectFindNothing()
{
    const QRect rect(10, 10, 100, 100);

    QCOMPARE(cropHandleAt(rect, QPoint(0, 0)), CropHandle::None);
    QCOMPARE(cropHandleAt(rect, QPoint(130, 60)), CropHandle::None);
    QCOMPARE(cropHandleAt(QRect(), QPoint(10, 10)), CropHandle::None);
}

void OcrCropGeometryTest::moveTranslatesAndClampsToBounds()
{
    const QRect rect(100, 100, 100, 100);
    const QRect bounds(50, 50, 200, 200); // left 50, right 249

    QCOMPARE(cropResizedRect(rect, CropHandle::Inside, QPoint(20, 15), QRect()), QRect(120, 115, 100, 100));
    QCOMPARE(cropResizedRect(rect, CropHandle::Inside, QPoint(-200, -200), bounds), QRect(50, 50, 100, 100));
    QCOMPARE(cropResizedRect(rect, CropHandle::Inside, QPoint(200, 200), bounds), QRect(150, 150, 100, 100));
}

void OcrCropGeometryTest::leftAndRightResizeKeepTheOppositeEdge()
{
    const QRect rect(100, 100, 100, 100); // right 199

    const QRect wider = cropResizedRect(rect, CropHandle::Left, QPoint(-20, 0), QRect());
    QCOMPARE(wider.left(), 80);
    QCOMPARE(wider.right(), 199);
    QCOMPARE(wider.width(), 120);

    const QRect narrower = cropResizedRect(rect, CropHandle::Right, QPoint(20, 0), QRect());
    QCOMPARE(narrower.left(), 100);
    QCOMPARE(narrower.right(), 219);
    QCOMPARE(narrower.width(), 120);
}

void OcrCropGeometryTest::topAndBottomResizeKeepTheOppositeEdge()
{
    const QRect rect(100, 100, 100, 100); // bottom 199

    const QRect taller = cropResizedRect(rect, CropHandle::Top, QPoint(0, -20), QRect());
    QCOMPARE(taller.top(), 80);
    QCOMPARE(taller.bottom(), 199);
    QCOMPARE(taller.height(), 120);

    const QRect shorter = cropResizedRect(rect, CropHandle::Bottom, QPoint(0, 20), QRect());
    QCOMPARE(shorter.top(), 100);
    QCOMPARE(shorter.bottom(), 219);
    QCOMPARE(shorter.height(), 120);
}

void OcrCropGeometryTest::cornerResizeChangesBothAxes()
{
    const QRect rect(100, 100, 100, 100);

    const QRect topLeft = cropResizedRect(rect, CropHandle::TopLeft, QPoint(-20, -20), QRect());
    QCOMPARE(topLeft, QRect(80, 80, 120, 120));

    const QRect bottomRight = cropResizedRect(rect, CropHandle::BottomRight, QPoint(20, 20), QRect());
    QCOMPARE(bottomRight, QRect(100, 100, 120, 120));

    const QRect topRight = cropResizedRect(rect, CropHandle::TopRight, QPoint(20, -20), QRect());
    QCOMPARE(topRight, QRect(100, 80, 120, 120));

    const QRect bottomLeft = cropResizedRect(rect, CropHandle::BottomLeft, QPoint(-20, 20), QRect());
    QCOMPARE(bottomLeft, QRect(80, 100, 120, 120));
}

void OcrCropGeometryTest::resizeStopsAtTheMinimumSize()
{
    const QRect rect(100, 100, 100, 100);

    const QRect squashed = cropResizedRect(rect, CropHandle::Left, QPoint(500, 0), QRect());
    QCOMPARE(squashed.width(), 8);
    QCOMPARE(squashed.right(), 199);

    const QRect flattened = cropResizedRect(rect, CropHandle::Top, QPoint(0, 500), QRect());
    QCOMPARE(flattened.height(), 8);
    QCOMPARE(flattened.bottom(), 199);
}

void OcrCropGeometryTest::resizeClampsToBounds()
{
    const QRect rect(100, 100, 100, 100);
    const QRect bounds(50, 50, 200, 200); // left 50, right 249

    const QRect left = cropResizedRect(rect, CropHandle::Left, QPoint(-100, 0), bounds);
    QCOMPARE(left.left(), 50);
    QCOMPARE(left.right(), 199);

    const QRect right = cropResizedRect(rect, CropHandle::Right, QPoint(100, 0), bounds);
    QCOMPARE(right.left(), 100);
    QCOMPARE(right.right(), 249);

    const QRect top = cropResizedRect(rect, CropHandle::Top, QPoint(0, -100), bounds);
    QCOMPARE(top.top(), 50);
    QCOMPARE(top.bottom(), 199);
}

QTEST_GUILESS_MAIN(OcrCropGeometryTest)

#include "main.moc"

#include "configuration.h"
#include "panels/floating_panel.h"
#include "panels/panel_layout_store.h"

#include <QApplication>
#include <QMouseEvent>
#include <QSettings>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>

using YACReader::Panels::FloatingPanel;
using YACReader::Panels::PanelCorner;
using YACReader::Panels::PanelLayoutStore;

namespace {

// The panel reads the reader's settings; a harness that does not want the
// developer's own ini file gives it a temporary one.
QSettings *testSettings = nullptr;

// A panel the tests can drive without a reader around it.
class TestPanel : public FloatingPanel
{
public:
    using FloatingPanel::FloatingPanel;
};

} // namespace

class FloatingPanelTest : public QObject
{
    Q_OBJECT
private slots:
    void initTestCase();
    void init();
    void draggingAPanelClampsItToTheReader();
    void aFractionPanelSurvivesAResize();
    void aDoubleClickReturnsThePanelToItsDefaultPlace();
    void aPanelGrownAtTheDefaultCornerStaysInsideTheReader();
    void hidingAPanelReportsItsVisibility();
    void aStoredPlaceIsReadBackOnTheNextOpening();
    void aPixelPanelKeepsThePointItWasGiven();
    void theGripResizesThePanelAndStoresItOnce();
    void aDragWritesItsPlaceOnlyAtTheEnd();
    void cleanupTestCase();
};

void FloatingPanelTest::initTestCase()
{
    static QTemporaryDir dir;
    QVERIFY(dir.isValid());
    testSettings = new QSettings(dir.filePath(QStringLiteral("YACReader.ini")), QSettings::IniFormat);
    Configuration::getConfiguration().load(testSettings);
}

void FloatingPanelTest::init()
{
    PanelLayoutStore::shared().reset();
}

void FloatingPanelTest::draggingAPanelClampsItToTheReader()
{
    QWidget parent;
    parent.resize(900, 700);
    TestPanel panel(&parent);
    panel.setLayoutId(QStringLiteral("test.clamp"));
    panel.resize(200, 120);
    panel.applyPosition(QPoint(10, 10));

    // Off the bottom and the right edge.
    panel.beginDrag(QPoint(400, 400));
    panel.moveDrag(QPoint(1900, 1800));
    panel.endDrag();
    QVERIFY(panel.geometry().right() <= parent.rect().right());
    QVERIFY(panel.geometry().bottom() <= parent.rect().bottom());

    // Off the top and the left edge: a panel is never left out of reach.
    panel.applyPosition(QPoint(10, 10));
    panel.beginDrag(QPoint(400, 400));
    panel.moveDrag(QPoint(0, 0));
    panel.endDrag();
    QCOMPARE(panel.pos(), QPoint(0, 0));
    QVERIFY(panel.geometry().right() <= parent.rect().right());
}

void FloatingPanelTest::aFractionPanelSurvivesAResize()
{
    QWidget parent;
    parent.resize(1200, 900);
    parent.show();
    TestPanel panel(&parent);
    panel.setLayoutId(QStringLiteral("test.fraction"));
    panel.resize(200, 100);
    panel.show();

    panel.applyPositionFraction(QPointF(0.4, 0.2));
    QCOMPARE(panel.pos(), QPoint(480, 180));

    // The same share of a larger reader is the same relative place, without the
    // caller reapplying it: the panel follows its parent.
    parent.resize(1600, 1200);
    QCOMPARE(panel.pos(), QPoint(640, 240));
    QCOMPARE(panel.positionFraction(), QPointF(0.4, 0.2));
}

void FloatingPanelTest::aDoubleClickReturnsThePanelToItsDefaultPlace()
{
    QWidget parent;
    parent.resize(1200, 900);
    parent.show();
    TestPanel panel(&parent);
    panel.setLayoutId(QStringLiteral("test.doubleclick"));
    panel.resize(200, 100);
    panel.show();
    panel.applyPositionFraction(QPointF(0.3, 0.4));
    QVERIFY(!panel.isAtDefaultPosition());

    const QPoint global = panel.mapToGlobal(QPoint(20, 10));
    QMouseEvent doubleClick(QEvent::MouseButtonDblClick, QPointF(20, 10), QPointF(global), Qt::LeftButton,
                            Qt::LeftButton, Qt::NoModifier);
    QApplication::sendEvent(&panel, &doubleClick);

    QVERIFY(panel.isAtDefaultPosition());
    QCOMPARE(panel.positionFraction(), QPointF(-1, -1));
    QCOMPARE(panel.pos(), QPoint(parent.width() - panel.width() - 8, parent.height() * 9 / 100));
}

// X5: the default corner follows the edge it is pinned to. A reader narrower than the panel and
// the margin leaves no positive corner, and a panel that grows while it sits there must be kept
// inside like a dragged one: the corner is 0, never a negative place off the reader.
void FloatingPanelTest::aPanelGrownAtTheDefaultCornerStaysInsideTheReader()
{
    {
        QWidget parent;
        parent.resize(150, 400);
        parent.show();
        TestPanel panel(&parent);
        panel.setLayoutId(QStringLiteral("test.narrowdefault"));
        panel.setDefaultCorner(PanelCorner::BottomRight);
        panel.resize(145, 100);
        panel.show();
        panel.applyPositionFraction(QPointF(-1, -1));

        QVERIFY(panel.pos().x() >= 0);
        QVERIFY(panel.geometry().right() <= parent.rect().right());
    }

    {
        QWidget parent;
        parent.resize(200, 300);
        parent.show();
        TestPanel panel(&parent);
        panel.setLayoutId(QStringLiteral("test.growncorner"));
        panel.setDefaultCorner(PanelCorner::BottomRight);
        panel.resize(150, 100);
        panel.show();
        panel.applyPositionFraction(QPointF(-1, -1));
        QCOMPARE(panel.pos().x(), 200 - 150 - 8);

        // The panel still fits in the reader, but the margin no longer does: the corner would
        // be -3 without the clamp, which is what the resize path used to move it to.
        panel.resize(195, 100);
        QVERIFY(panel.pos().x() >= 0);
        QVERIFY(panel.geometry().right() <= parent.rect().right());
    }
}

void FloatingPanelTest::hidingAPanelReportsItsVisibility()
{
    TestPanel panel;
    panel.setLayoutId(QStringLiteral("test.visibility"));
    panel.resize(200, 100);
    QSignalSpy spy(&panel, &FloatingPanel::visibilityChanged);

    panel.show();
    QCOMPARE(spy.count(), 1);
    QCOMPARE(spy.at(0).at(0).toBool(), true);

    panel.hide();
    QCOMPARE(spy.count(), 2);
    QCOMPARE(spy.at(1).at(0).toBool(), false);
}

void FloatingPanelTest::aStoredPlaceIsReadBackOnTheNextOpening()
{
    QWidget parent;
    parent.resize(1200, 900);
    parent.show();
    {
        TestPanel panel(&parent);
        panel.setLayoutId(QStringLiteral("test.reopen"));
        panel.resize(200, 100);
        panel.show();
        panel.applyPositionFraction(QPointF(0.25, 0.3));
        panel.storePosition();
        QVERIFY(PanelLayoutStore::shared().hasPosition(QStringLiteral("test.reopen")));
    }
    {
        TestPanel panel(&parent);
        panel.setLayoutId(QStringLiteral("test.reopen"));
        panel.resize(200, 100);
        panel.show();
        panel.restorePosition();
        QCOMPARE(panel.pos(), QPoint(300, 270));
        QCOMPARE(panel.positionFraction(), QPointF(0.25, 0.3));
    }
}

void FloatingPanelTest::aPixelPanelKeepsThePointItWasGiven()
{
    QWidget parent;
    parent.resize(1200, 900);
    parent.show();
    {
        TestPanel panel(&parent);
        panel.setLayoutId(QStringLiteral("test.pixels"));
        panel.setAnchor(FloatingPanel::Anchor::Pixels);
        panel.resize(200, 100);
        panel.show();
        panel.applyPosition(QPoint(140, 260));
        panel.storePosition();
    }
    {
        TestPanel panel(&parent);
        panel.setLayoutId(QStringLiteral("test.pixels"));
        panel.setAnchor(FloatingPanel::Anchor::Pixels);
        panel.resize(200, 100);
        panel.show();
        panel.restorePosition();
        QCOMPARE(panel.pos(), QPoint(140, 260));
    }
}

void FloatingPanelTest::theGripResizesThePanelAndStoresItOnce()
{
    QWidget parent;
    parent.resize(900, 800);
    parent.show();
    TestPanel panel(&parent);
    panel.setLayoutId(QStringLiteral("test.grip"));
    panel.setResizable(true);
    panel.resize(300, 240);
    panel.show();
    QTest::qWait(10);

    auto *grip = panel.findChild<QWidget *>(QStringLiteral("floatingPanelGrip"));
    QVERIFY(grip != nullptr);

    const QSize start = panel.size();
    const QPoint startGlobal = grip->mapToGlobal(QPoint(4, 4));
    const QPoint delta(40, 50);

    QMouseEvent press(QEvent::MouseButtonPress, QPointF(4, 4), QPointF(startGlobal), Qt::LeftButton,
                      Qt::LeftButton, Qt::NoModifier);
    QApplication::sendEvent(grip, &press);
    QMouseEvent move(QEvent::MouseMove, QPointF(4 + delta.x(), 4 + delta.y()), QPointF(startGlobal + delta),
                     Qt::NoButton, Qt::LeftButton, Qt::NoModifier);
    QApplication::sendEvent(grip, &move);

    QVERIFY(panel.width() > start.width());
    QVERIFY(panel.height() > start.height());
    // A drag in progress is not a decision yet: nothing is written until the
    // button comes back up.
    QVERIFY(!PanelLayoutStore::shared().hasSize(QStringLiteral("test.grip")));

    QMouseEvent release(QEvent::MouseButtonRelease, QPointF(4 + delta.x(), 4 + delta.y()),
                        QPointF(startGlobal + delta), Qt::LeftButton, Qt::NoButton, Qt::NoModifier);
    QApplication::sendEvent(grip, &release);

    QCOMPARE(PanelLayoutStore::shared().size(QStringLiteral("test.grip")), panel.size());
}

void FloatingPanelTest::aDragWritesItsPlaceOnlyAtTheEnd()
{
    QWidget parent;
    parent.resize(1000, 800);
    parent.show();
    TestPanel panel(&parent);
    panel.setLayoutId(QStringLiteral("test.dragstore"));
    panel.resize(200, 100);
    panel.show();
    panel.applyPosition(QPoint(100, 80));
    QSignalSpy spy(&panel, &FloatingPanel::positionChanged);

    panel.beginDrag(QPoint(100, 100));
    panel.moveDrag(QPoint(150, 140));
    QVERIFY(!PanelLayoutStore::shared().hasPosition(QStringLiteral("test.dragstore")));
    QVERIFY(spy.isEmpty());

    panel.moveDrag(QPoint(200, 180));
    panel.endDrag();
    QCOMPARE(spy.count(), 1);
    QCOMPARE(PanelLayoutStore::shared().positionFraction(QStringLiteral("test.dragstore")),
             QPointF(200.0 / 1000.0, 160.0 / 800.0));
}

void FloatingPanelTest::cleanupTestCase()
{
    delete testSettings;
    testSettings = nullptr;
}

QTEST_MAIN(FloatingPanelTest)
#include "main.moc"

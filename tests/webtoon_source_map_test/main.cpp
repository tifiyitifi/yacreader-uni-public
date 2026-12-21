#include "webtoon/webtoon_source_map.h"

#include <QAction>
#include <QCoreApplication>
#include <QFontMetrics>
#include <QImage>
#include <QMenu>
#include <QScrollArea>
#include <QScrollBar>
#include <QSignalSpy>
#include <QtTest>

using namespace Webtoon;

namespace {

QImage whitePage(int width, int height)
{
    QImage image(width, height, QImage::Format_RGB32);
    image.fill(Qt::white);
    return image;
}

// A page painted as one flat colour: a wash over it is visible as a different
// colour, and the drawing under a mark is easy to compare.
QImage greenPage(int width, int height)
{
    QImage image(width, height, QImage::Format_RGB32);
    image.fill(QColor(0, 180, 0));
    return image;
}

Slice band(int page, int top, int bottom)
{
    Slice slice;
    slice.sourcePage = page;
    slice.top = top;
    slice.bottom = bottom;
    return slice;
}

// A strip wide enough for a 200 px page: the page fills 292 px, so a stored row
// is 1.46 widget pixels.
void prepare(WebtoonSourceMap &map, const QVector<Slice> &bands)
{
    map.resize(300, 800);
    for (const Slice &slice : bands) {
        map.setPageImage(slice.sourcePage, whitePage(200, 1000));
    }
    map.setBands(bands);
    map.show();
}

int luma(const QColor &color)
{
    return qRound(0.299 * color.red() + 0.587 * color.green() + 0.114 * color.blue());
}

} // namespace

class WebtoonSourceMapTest : public QObject
{
    Q_OBJECT
private slots:
    void theStripStacksThePages();
    void theStripShowsTheWholeBook();
    void theBoxIsTheCurrentBand();
    void aDiscardedRangeKeepsItsPicture();
    void theMachineBandKeepsItsPicture();
    void theBandIsLitAndTheRestIsDimmed();
    void theStripScrollsToTheCurrentBand();
    void theFitWidthShowsTheWholePage();
    void theWidthHandleAsksForANewWidth();
    void theHandleSaysItCanBeDragged();
    void aDoubleClickOnTheEdgeAsksToFit();
    void theBoxEdgeAsksForACutMove();
    void theBottomEdgeMovesTheBottomCut();
    void aClickOnTheSourcePageAddsALine();
    void aClickOnTheBrowsingStripAsksForThatRow();
    void aClickOnACompressedBandAsksForThatRow();
    void theMachineBandCarriesTheSameBadgeInGrey();
    void theBrowseMenuTogglesAndEdits();
    void theBoxEdgeIsAskedForOnlyWhenItIsReleased();
    void followCurrentBandScrollsEvenWhenTheBandDidNotMove();
    void thePagesCarryTheirNumberBesideThem();
    void aFourDigitPageNumberFitsItsGutter();
    void aClickOnTheNumberGutterIsNotALine();
    void theFocusClickGuardSwallowsTheFirstPress();
    void theFullViewFitsThePageNotTheWidth();
    void aTallStripWindowsTheBookAroundTheBand();
    void aPageTurnPutsThePageAtTheTop();
    void onlyThePagesOnScreenKeepTheirImages();
    void theWholePagePaintsItsOwnGroundAndTouches();
    void theFitDoesNotFollowTheSlice();
    void theSamePagesAreNotLaidOutAgain();
    void anImageWithAKnownSizeOnlyRepaintsTheStrip();
};

void WebtoonSourceMapTest::theStripStacksThePages()
{
    WebtoonSourceMap map;
    prepare(map, { band(0, 0, 900), band(1, 0, 500) });

    QVERIFY(!map.pageRect(0).isEmpty());
    QVERIFY(!map.pageRect(1).isEmpty());
    QCOMPARE(map.pageRect(1).top(), map.pageRect(0).bottom() + 1 + 4);
    QCOMPARE(map.pageRect(1).width(), map.pageWidth());
    QCOMPARE(map.pageWidth(), map.contentWidth() - map.numberGutter() - map.scrollbarGutter());
    QCOMPARE(map.contentHeight(), map.pageRect(1).bottom() + 1);
    QVERIFY(map.contentHeight() > 800);

    // A page the strip does not show has no rectangle.
    QVERIFY(map.pageRect(2).isEmpty());
}

void WebtoonSourceMapTest::theBoxIsTheCurrentBand()
{
    WebtoonSourceMap map;
    prepare(map, { band(0, 0, 900), band(1, 0, 500) });

    const QRect first = map.bandRect(0);
    QCOMPARE(first, map.rowRect(0, 0, 900));
    QCOMPARE(first.top(), map.pageRect(0).top());
    QVERIFY(first.bottom() <= map.pageRect(0).bottom());

    const QRect second = map.bandRect(1);
    QCOMPARE(second, map.rowRect(1, 0, 500));
    QCOMPARE(second.top(), map.pageRect(1).top());
    QVERIFY(second.bottom() < map.pageRect(1).bottom());

    QVERIFY(map.bandRect(2).isEmpty());
}

void WebtoonSourceMapTest::aDiscardedRangeKeepsItsPicture()
{
    // W14: a dropped range carries its minus badge, not a wash over the drawing.
    // The strip is where the reader checks what a drop hides.
    WebtoonSourceMap map;
    map.resize(300, 1200);
    map.setSourcePages(1, { QSize(200, 1000) });
    map.setPageImage(0, greenPage(200, 1000));
    map.setBands({ band(0, 0, 1000) });
    map.setDiscards({ UserDiscard { 0, 200, 400 } });
    map.show();
    QTest::qWait(20);

    const QImage image = map.grab().toImage();
    QVERIFY(!image.isNull());
    const int offset = map.scrollOffset();
    // Away from the centre of the dropped range: the minus badge sits there.
    const QRect droppedArea = map.rowRect(0, 200, 400);
    const QPoint dropped = QPoint(droppedArea.left() + 8, droppedArea.top() + 12) - QPoint(0, offset);
    const QPoint kept = map.rowRect(0, 700, 740).center() - QPoint(0, offset);
    QVERIFY(dropped.y() >= 0 && dropped.y() < image.height());
    QVERIFY(kept.y() >= 0 && kept.y() < image.height());

    // Both samples are inside the band, so the same veil darkens them: the
    // drawing keeps its own colour under the mark, with no red wash.
    const QColor droppedColor = image.pixelColor(dropped);
    QVERIFY(qAbs(droppedColor.green() - image.pixelColor(kept).green()) <= 2);
    QVERIFY(droppedColor.red() < 8);

    // The reader's red minus is still painted.
    int badge = 0;
    for (int y = qMax(0, droppedArea.top() - offset); y < qMin(image.height(), droppedArea.bottom() - offset); ++y) {
        for (int x = droppedArea.left(); x <= droppedArea.right(); ++x) {
            const QColor pixel = image.pixelColor(x, y);
            if (pixel.red() > 140 && pixel.green() < 90 && pixel.blue() < 90) {
                ++badge;
            }
        }
    }
    QVERIFY(badge > 100);
}

void WebtoonSourceMapTest::theMachineBandKeepsItsPicture()
{
    // W65: the machine's compressed band keeps its grey badge and leaves the
    // drawing under it readable.
    WebtoonSourceMap map;
    map.resize(300, 1200);
    map.setSourcePages(1, { QSize(200, 1000) });
    map.setPageImage(0, greenPage(200, 1000));
    map.setBands({ band(0, 0, 1000) });
    map.setCompressedRanges(0, { qMakePair(200, 400) });
    map.show();
    QTest::qWait(20);

    const QImage image = map.grab().toImage();
    QVERIFY(!image.isNull());
    const int offset = map.scrollOffset();
    const QRect bandArea = map.rowRect(0, 200, 400);
    const QPoint marked = QPoint(bandArea.left() + 8, bandArea.top() + 12) - QPoint(0, offset);
    const QPoint kept = map.rowRect(0, 700, 740).center() - QPoint(0, offset);
    QVERIFY(marked.y() >= 0 && marked.y() < image.height());
    QVERIFY(kept.y() >= 0 && kept.y() < image.height());

    const QColor markedColor = image.pixelColor(marked);
    QVERIFY(qAbs(markedColor.green() - image.pixelColor(kept).green()) <= 2);
    QVERIFY(markedColor.red() < 8);

    // The grey disc of the machine is still there: the page is green, so a
    // pixel with all three channels lit is the neutral badge (or its minus).
    int badge = 0;
    for (int y = qMax(0, bandArea.top() - offset); y < qMin(image.height(), bandArea.bottom() - offset); ++y) {
        for (int x = bandArea.left(); x <= bandArea.right(); ++x) {
            const QColor pixel = image.pixelColor(x, y);
            if (pixel.red() > 100 && pixel.green() > 100 && pixel.blue() > 100) {
                ++badge;
            }
        }
    }
    QVERIFY(badge > 100);
}

void WebtoonSourceMapTest::theStripShowsTheWholeBook()
{
    WebtoonSourceMap map;
    map.resize(300, 800);
    map.setSourcePages(3, { QSize(200, 1000), QSize(200, 500), QSize(200, 1000) });
    map.setBands({ band(1, 100, 300) });
    map.show();

    // Every file page is laid out, in order, by its stored size.
    QVERIFY(!map.pageRect(0).isEmpty());
    QVERIFY(!map.pageRect(1).isEmpty());
    QVERIFY(!map.pageRect(2).isEmpty());
    QCOMPARE(map.pageRect(1).top(), map.pageRect(0).bottom() + 1 + 4);
    QCOMPARE(map.pageRect(2).top(), map.pageRect(1).bottom() + 1 + 4);
    QCOMPARE(map.pageRect(0).width(), map.pageWidth());
    QCOMPARE(map.contentHeight(), map.pageRect(2).bottom() + 1);
    QCOMPARE(map.pageRect(0).height(), qRound(map.pageWidth() * 1000.0 / 200.0));

    // A page outside the book has no rectangle.
    QVERIFY(map.pageRect(3).isEmpty());
    // The band is the second page, rows 100-300 of it.
    QCOMPARE(map.bandRect(0).top(), map.pageRect(1).top() + qRound(100.0 * map.pageRect(1).height() / 500.0));
}

void WebtoonSourceMapTest::theBandIsLitAndTheRestIsDimmed()
{
    WebtoonSourceMap map;
    map.resize(300, 1200);
    map.setSourcePages(2, { QSize(200, 1000), QSize(200, 1000) });
    map.setPageImage(0, whitePage(200, 1000));
    map.setPageImage(1, whitePage(200, 1000));
    map.setBands({ band(1, 200, 500) });
    map.show();
    QTest::qWait(20);

    const QImage image = map.grab().toImage();
    QVERIFY(!image.isNull());
    const int offset = map.scrollOffset();
    const QPoint lit = map.bandRect(0).center() - QPoint(0, offset);
    const QPoint dark = map.rowRect(1, 50, 90).center() - QPoint(0, offset);
    QVERIFY(lit.y() >= 0 && lit.y() < image.height());
    QVERIFY(dark.y() >= 0 && dark.y() < image.height());

    // The band is what the reader is looking at: the rest of the book is dark.
    QVERIFY(luma(image.pixelColor(lit)) > luma(image.pixelColor(dark)) + 80);
    QVERIFY(luma(image.pixelColor(lit)) > 200);
}

void WebtoonSourceMapTest::theFitWidthShowsTheWholePage()
{
    WebtoonSourceMap map;
    map.resize(300, 600);
    map.setSourcePages(2, { QSize(200, 1000), QSize(200, 400) });
    map.setBands({ band(0, 0, 500) });
    map.show();

    // 600 pixels of height and a page twice as tall as wide: 120 pixels of
    // page, plus the number slot, the scroll bar and the drag handle.
    QCOMPARE(map.fittedWidth(600, 300),
             120 + map.numberGutter() + map.scrollbarGutter() + WebtoonSourceMap::HandleWidth);
    // The reader's width is a maximum, not a minimum.
    QCOMPARE(map.fittedWidth(600, 100), 100);
    // A page wider than the room allows still gets the readable minimum.
    QCOMPARE(map.fittedWidth(100, 300), 96);
    // A short page does not make the strip wider than the reader asked.
    map.setBands({ band(1, 0, 200) });
    QCOMPARE(map.fittedWidth(600, 300), 300);
}

void WebtoonSourceMapTest::theStripScrollsToTheCurrentBand()
{
    WebtoonSourceMap map;
    map.resize(300, 200);
    map.setPageImage(0, whitePage(200, 1000));
    map.setPageImage(1, whitePage(200, 1000));
    map.setBands({ band(1, 800, 1000) });
    map.show();

    QTRY_VERIFY(map.scrollOffset() > 0);
    // The band is what the reader is meant to see: its middle is inside the
    // viewport.
    const QRect area = map.bandRect(0);
    QVERIFY(map.scrollOffset() <= area.center().y() - 100);
}

void WebtoonSourceMapTest::theWidthHandleAsksForANewWidth()
{
    WebtoonSourceMap map;
    prepare(map, { band(0, 0, 900) });
    QSignalSpy dragged(&map, &WebtoonSourceMap::widthDragged);

    const QPoint handle(map.width() - 4, map.height() / 2);
    QTest::mousePress(&map, Qt::LeftButton, Qt::NoModifier, handle);
    QTest::mouseMove(&map, handle - QPoint(40, 0), 10);
    QTest::mouseRelease(&map, Qt::LeftButton, Qt::NoModifier, handle - QPoint(40, 0));

    QVERIFY(!dragged.isEmpty());
    // The strip asks for a width; the window is what clamps and stores it.
    QVERIFY(dragged.last().at(0).toInt() < 300);
}

void WebtoonSourceMapTest::theHandleSaysItCanBeDragged()
{
    WebtoonSourceMap map;
    prepare(map, { band(0, 0, 900) });

    // Over the handle the pointer says the edge resizes; away from it the strip
    // keeps the plain cursor of the mode it is in.
    QTest::mouseMove(&map, QPoint(map.width() - 4, map.height() / 2));
    QCOMPARE(map.cursor().shape(), Qt::SizeHorCursor);
    QTest::mouseMove(&map, QPoint(map.width() / 2, map.height() / 2));
    QCOMPARE(map.cursor().shape(), Qt::ArrowCursor);

    // Leaving the strip with the pointer still on the handle restores it too.
    QTest::mouseMove(&map, QPoint(map.width() - 4, map.height() / 2));
    QCOMPARE(map.cursor().shape(), Qt::SizeHorCursor);
    QEvent leave(QEvent::Leave);
    QCoreApplication::sendEvent(&map, &leave);
    QCOMPARE(map.cursor().shape(), Qt::ArrowCursor);
}

void WebtoonSourceMapTest::aDoubleClickOnTheEdgeAsksToFit()
{
    WebtoonSourceMap map;
    prepare(map, { band(0, 0, 900) });
    QSignalSpy fit(&map, &WebtoonSourceMap::fitRequested);

    QTest::mouseDClick(&map, Qt::LeftButton, Qt::NoModifier, QPoint(map.width() - 4, map.height() / 2));
    QCOMPARE(fit.count(), 1);
}

void WebtoonSourceMapTest::theBoxEdgeAsksForACutMove()
{
    WebtoonSourceMap map;
    prepare(map, { band(0, 0, 900) });
    map.setBandsEditable(true);
    QTest::qWait(20);

    auto *scroll = map.findChild<QScrollArea *>(QStringLiteral("webtoonSourceMapScroll"));
    QVERIFY(scroll != nullptr);
    QWidget *canvas = scroll->widget();
    QVERIFY(canvas != nullptr);

    const QRect box = map.bandRect(0);
    QVERIFY(!box.isEmpty());
    QSignalSpy moved(&map, &WebtoonSourceMap::bandMoved);
    const QPoint from(box.center().x(), box.top() + 2);
    const QPoint to(box.center().x(), box.top() + 50);
    QTest::mousePress(canvas, Qt::LeftButton, Qt::NoModifier, from);
    QTest::mouseMove(canvas, to, 10);
    QTest::mouseRelease(canvas, Qt::LeftButton, Qt::NoModifier, to);

    QCOMPARE(moved.count(), 1);
    QCOMPARE(moved.at(0).at(0).toInt(), 0);
    QCOMPARE(moved.at(0).at(1).toInt(), 0);
    QVERIFY(moved.at(0).at(2).toInt() > 0);
}

void WebtoonSourceMapTest::theBottomEdgeMovesTheBottomCut()
{
    WebtoonSourceMap map;
    prepare(map, { band(0, 0, 900) });
    map.setBandsEditable(true);
    QTest::qWait(20);

    auto *scroll = map.findChild<QScrollArea *>(QStringLiteral("webtoonSourceMapScroll"));
    QVERIFY(scroll != nullptr);
    QWidget *canvas = scroll->widget();
    QVERIFY(canvas != nullptr);

    const QRect box = map.bandRect(0);
    QVERIFY(!box.isEmpty());
    QSignalSpy moved(&map, &WebtoonSourceMap::bandMoved);
    const QPoint from(box.center().x(), box.bottom() - 2);
    const QPoint to(box.center().x(), box.bottom() - 50);
    QTest::mousePress(canvas, Qt::LeftButton, Qt::NoModifier, from);
    QTest::mouseMove(canvas, to, 10);
    QTest::mouseRelease(canvas, Qt::LeftButton, Qt::NoModifier, to);

    // The bottom edge asks for the bottom cut of the slice, moved up.
    QCOMPARE(moved.count(), 1);
    QCOMPARE(moved.at(0).at(0).toInt(), 0);
    QCOMPARE(moved.at(0).at(1).toInt(), 900);
    QVERIFY(moved.at(0).at(2).toInt() < 900);
    QVERIFY(moved.at(0).at(2).toInt() > 0);
}

void WebtoonSourceMapTest::aClickOnTheSourcePageAddsALine()
{
    WebtoonSourceMap map;
    prepare(map, { band(0, 0, 1000) });
    map.setDrawingEnabled(true);
    QTest::qWait(20);

    auto *scroll = map.findChild<QScrollArea *>(QStringLiteral("webtoonSourceMapScroll"));
    QVERIFY(scroll != nullptr);
    QWidget *canvas = scroll->widget();
    QVERIFY(canvas != nullptr);

    const QRect area = map.pageRect(0);
    QVERIFY(!area.isEmpty());
    QSignalSpy added(&map, &WebtoonSourceMap::cutRequested);
    QSignalSpy toggled(&map, &WebtoonSourceMap::discardToggled);
    QSignalSpy compressed(&map, &WebtoonSourceMap::compressedToggled);

    // A click on the source page is a line at that row, the same as in the
    // middle: the region toggles moved to the right click menu.
    QTest::mouseClick(canvas, Qt::LeftButton, Qt::NoModifier, area.center());

    QCOMPARE(added.count(), 1);
    QCOMPARE(added.at(0).at(0).toInt(), 0);
    QVERIFY(added.at(0).at(1).toInt() > 0);
    QVERIFY(added.at(0).at(1).toInt() < 1000);
    QCOMPARE(toggled.count(), 0);
    QCOMPARE(compressed.count(), 0);
}

void WebtoonSourceMapTest::aClickOnTheBrowsingStripAsksForThatRow()
{
    WebtoonSourceMap map;
    prepare(map, { band(0, 0, 500) });
    QTest::qWait(20);

    auto *scroll = map.findChild<QScrollArea *>(QStringLiteral("webtoonSourceMapScroll"));
    QVERIFY(scroll != nullptr);
    QWidget *canvas = scroll->widget();
    QVERIFY(canvas != nullptr);

    QSignalSpy activated(&map, &WebtoonSourceMap::regionActivated);
    const QRect area = map.rowRect(0, 200, 260);
    QTest::mouseClick(canvas, Qt::LeftButton, Qt::NoModifier, area.center());

    QCOMPARE(activated.count(), 1);
    QCOMPARE(activated.at(0).at(0).toInt(), 0);
    const int row = activated.at(0).at(1).toInt();
    QVERIFY(row >= 200 && row < 260);
}

void WebtoonSourceMapTest::aClickOnACompressedBandAsksForThatRow()
{
    WebtoonSourceMap map;
    prepare(map, { band(0, 0, 400), band(0, 700, 1000) });
    map.setCompressedRanges(0, { qMakePair(400, 700) });
    QTest::qWait(20);

    auto *scroll = map.findChild<QScrollArea *>(QStringLiteral("webtoonSourceMapScroll"));
    QVERIFY(scroll != nullptr);
    QWidget *canvas = scroll->widget();
    QVERIFY(canvas != nullptr);

    QSignalSpy activated(&map, &WebtoonSourceMap::regionActivated);
    QTest::mouseClick(canvas, Qt::LeftButton, Qt::NoModifier, map.rowRect(0, 540, 560).center());

    // The band has no slice of its own, but the click still names the page and
    // the row; the viewer chooses the nearest slice.
    QCOMPARE(activated.count(), 1);
    QCOMPARE(activated.at(0).at(0).toInt(), 0);
    const int row = activated.at(0).at(1).toInt();
    QVERIFY(row >= 540 && row < 560);
}

void WebtoonSourceMapTest::theMachineBandCarriesTheSameBadgeInGrey()
{
    WebtoonSourceMap map;
    prepare(map, { band(0, 0, 400), band(0, 700, 1000) });
    map.setCompressedRanges(0, { qMakePair(400, 700) });
    QTest::qWait(20);

    auto *scroll = map.findChild<QScrollArea *>(QStringLiteral("webtoonSourceMapScroll"));
    QVERIFY(scroll != nullptr);
    QWidget *canvas = scroll->widget();
    QVERIFY(canvas != nullptr);

    const QImage image = canvas->grab().toImage();
    QVERIFY(!image.isNull());
    const QRect area = map.rowRect(0, 480, 620);
    QVERIFY(!area.isEmpty());

    // The band carries the badge the reader's own mark uses, in the neutral
    // grey of the machine: a filled disc, much darker than the wash it sits on.
    int badge = 0;
    for (int y = area.top(); y < area.bottom(); ++y) {
        for (int x = area.left(); x < area.right(); ++x) {
            const QColor pixel = image.pixelColor(x, y);
            if (pixel.red() >= 120 && pixel.red() <= 160 && qAbs(pixel.red() - pixel.green()) <= 8 &&
                qAbs(pixel.green() - pixel.blue()) <= 12) {
                ++badge;
            }
        }
    }
    QVERIFY(badge > 200);
}

void WebtoonSourceMapTest::theBrowseMenuTogglesAndEdits()
{
    WebtoonSourceMap map;
    prepare(map, { band(0, 0, 400), band(0, 700, 1000) });
    map.setCompressedRanges(0, { qMakePair(400, 700) });
    QTest::qWait(20);

    QSignalSpy edit(&map, &WebtoonSourceMap::regionEditRequested);

    // A blank the automatic cut compressed: the one action asks for it back and
    // opens the manual cut there.
    QMenu *bandMenu = map.createBrowseRegionMenu(map.rowRect(0, 540, 560).center());
    QVERIFY(bandMenu != nullptr);
    QAction *showBand = nullptr;
    for (QAction *action : bandMenu->actions()) {
        if (action->objectName() == QStringLiteral("webtoonStripShowBand")) {
            showBand = action;
        }
    }
    QVERIFY(showBand != nullptr);
    showBand->trigger();
    QCOMPARE(edit.count(), 1);
    QCOMPARE(edit.at(0).at(0).toInt(), 0);
    QCOMPARE(edit.at(0).at(1).toInt(), 400);
    QCOMPARE(edit.at(0).at(2).toInt(), 700);
    QCOMPARE(edit.at(0).at(3).toBool(), true);
    delete bandMenu;

    // A visible region: the same one action drops it and opens the cut.
    QMenu *regionMenu = map.createBrowseRegionMenu(map.rowRect(0, 100, 150).center());
    QVERIFY(regionMenu != nullptr);
    QAction *editRegion = nullptr;
    for (QAction *action : regionMenu->actions()) {
        if (action->objectName() == QStringLiteral("webtoonStripEditRegion")) {
            editRegion = action;
        }
    }
    QVERIFY(editRegion != nullptr);
    editRegion->trigger();
    QCOMPARE(edit.count(), 2);
    QCOMPARE(edit.at(1).at(0).toInt(), 0);
    QCOMPARE(edit.at(1).at(1).toInt(), 0);
    QCOMPARE(edit.at(1).at(2).toInt(), 1000);
    QCOMPARE(edit.at(1).at(3).toBool(), false);
    delete regionMenu;
}

void WebtoonSourceMapTest::theBoxEdgeIsAskedForOnlyWhenItIsReleased()
{
    WebtoonSourceMap map;
    prepare(map, { band(0, 0, 900) });
    map.setBandsEditable(true);
    QTest::qWait(20);

    auto *scroll = map.findChild<QScrollArea *>(QStringLiteral("webtoonSourceMapScroll"));
    QVERIFY(scroll != nullptr);
    QWidget *canvas = scroll->widget();
    QVERIFY(canvas != nullptr);

    const QRect box = map.bandRect(0);
    QVERIFY(!box.isEmpty());
    QSignalSpy moved(&map, &WebtoonSourceMap::bandMoved);
    const QImage before = map.grab().toImage();
    const QPoint from(box.center().x(), box.top() + 2);
    const QPoint to(box.center().x(), box.top() + 50);
    QTest::mousePress(canvas, Qt::LeftButton, Qt::NoModifier, from);
    QTest::mouseMove(canvas, to, 10);

    // The strip draws the edge under the pointer, but it asks for nothing yet:
    // the page in the middle is only recut when the edge is let go.
    QCOMPARE(moved.count(), 0);
    QVERIFY(map.grab().toImage() != before);

    QTest::mouseRelease(canvas, Qt::LeftButton, Qt::NoModifier, to);
    QCOMPARE(moved.count(), 1);
}

void WebtoonSourceMapTest::followCurrentBandScrollsEvenWhenTheBandDidNotMove()
{
    WebtoonSourceMap map;
    map.resize(300, 200);
    map.setPageImage(0, whitePage(200, 1000));
    map.setPageImage(1, whitePage(200, 1000));
    const QVector<Slice> bands = { band(1, 800, 1000) };
    map.setBands(bands);
    map.show();

    QTRY_VERIFY(map.scrollOffset() > 0);
    const QRect area = map.bandRect(0);
    const int followed = map.scrollOffset();
    QVERIFY(followed <= area.center().y() - 100);

    // The reader scrolled the strip away, and the band did not change: the strip
    // stays where the reader left it.
    map.findChild<QScrollArea *>(QStringLiteral("webtoonSourceMapScroll"))
            ->verticalScrollBar()
            ->setValue(0);
    QCOMPARE(map.scrollOffset(), 0);
    map.setBands(bands);
    QCOMPARE(map.scrollOffset(), 0);

    // Ending a session asks for the band explicitly, and that moves the strip
    // even though the band is the one it already had.
    map.followCurrentBand();
    QTRY_COMPARE(map.scrollOffset(), followed);
}

void WebtoonSourceMapTest::thePagesCarryTheirNumberBesideThem()
{
    WebtoonSourceMap map;
    prepare(map, { band(0, 0, 1000) });
    QTest::qWait(20);

    // The number has a slot of its own on the right of the page, between the
    // page and the drag handle: it never covers the drawing.
    const QRect number = map.pageNumberRect(0);
    QVERIFY(!number.isEmpty());
    QCOMPARE(number.left(), map.pageRect(0).right() + 1);
    QCOMPARE(number.width(), map.numberGutter());
    QVERIFY(!number.intersects(map.pageRect(0)));
    // The slot ends before the scroll bar: the bar must not cover a digit.
    QVERIFY(map.scrollbarGutter() > 0);
    QCOMPARE(number.right(), map.contentWidth() - map.scrollbarGutter() - 1);
    QVERIFY(map.pageNumberRect(1).isEmpty());

    // The number is painted, not just laid out.
    const QImage image = map.grab().toImage();
    int bright = 0;
    for (int y = number.top(); y < qMin(number.bottom(), 40); ++y) {
        for (int x = number.left(); x <= number.right(); ++x) {
            const QColor pixel = image.pixelColor(x, y);
            if (luma(pixel) > 150) {
                ++bright;
            }
        }
    }
    QVERIFY2(bright > 0, "the file page number is not painted");

    // The full source view has no gutter; its page width follows the fit mode,
    // not the strip's width.
    map.setFullView(true);
    QVERIFY(map.pageNumberRect(0).isEmpty());
    QVERIFY(map.pageWidth() <= map.contentWidth());
}

void WebtoonSourceMapTest::aFourDigitPageNumberFitsItsGutter()
{
    WebtoonSourceMap map;
    map.resize(300, 800);
    map.setPageImage(0, whitePage(200, 1000));
    map.setBands({ band(0, 0, 1000) });
    map.show();
    QTest::qWait(20);

    // Three digits fit the slot the strip has always had.
    QCOMPARE(map.numberGutter(), WebtoonSourceMap::NumberGutter);

    // A book whose numbers reach four digits widens the slot, so the first
    // digit is not cut off: the text is right aligned, so it overflows to the
    // left, where the strip clips it.
    map.setSourcePages(1200, { });
    auto *scroll = map.findChild<QScrollArea *>(QStringLiteral("webtoonSourceMapScroll"));
    QVERIFY(scroll != nullptr);
    QWidget *canvas = scroll->widget();
    QVERIFY(canvas != nullptr);
    QFont font = canvas->font();
    font.setPixelSize(10);
    const int widest = QFontMetrics(font).horizontalAdvance(QStringLiteral("1200"));
    QVERIFY(map.numberGutter() > WebtoonSourceMap::NumberGutter);
    QVERIFY2(map.numberGutter() - 5 >= widest,
             qPrintable(QStringLiteral("slot %1 is narrower than %2").arg(map.numberGutter()).arg(widest)));
    // The page keeps its own geometry: the wider slot is taken out of it.
    QCOMPARE(map.pageWidth(), map.contentWidth() - map.numberGutter() - map.scrollbarGutter());
}

void WebtoonSourceMapTest::aClickOnTheNumberGutterIsNotALine()
{
    WebtoonSourceMap map;
    prepare(map, { band(0, 0, 1000) });
    map.setDrawingEnabled(true);
    QTest::qWait(20);

    auto *scroll = map.findChild<QScrollArea *>(QStringLiteral("webtoonSourceMapScroll"));
    QVERIFY(scroll != nullptr);
    QWidget *canvas = scroll->widget();
    QVERIFY(canvas != nullptr);

    const QRect page = map.pageRect(0);
    const QRect number = map.pageNumberRect(0);
    QVERIFY(!page.isEmpty());
    QVERIFY(!number.isEmpty());
    QSignalSpy added(&map, &WebtoonSourceMap::cutRequested);

    QTest::mouseClick(canvas, Qt::LeftButton, Qt::NoModifier, QPoint(number.center().x(), page.center().y()));

    QCOMPARE(added.count(), 0);
}

void WebtoonSourceMapTest::theFocusClickGuardSwallowsTheFirstPress()
{
    WebtoonSourceMap map;
    prepare(map, { band(0, 0, 1000) });
    map.setDrawingEnabled(true);
    QTest::qWait(20);

    auto *scroll = map.findChild<QScrollArea *>(QStringLiteral("webtoonSourceMapScroll"));
    QVERIFY(scroll != nullptr);
    QWidget *canvas = scroll->widget();
    QVERIFY(canvas != nullptr);

    const QRect page = map.pageRect(0);
    QSignalSpy added(&map, &WebtoonSourceMap::cutRequested);
    QSignalSpy used(&map, &WebtoonSourceMap::focusGuardUsed);
    map.setFocusClickGuard(true);

    // The first press after the window comes back only brings it back.
    QTest::mouseClick(canvas, Qt::LeftButton, Qt::NoModifier, page.center());
    QCOMPARE(added.count(), 0);
    QCOMPARE(used.count(), 1);
    QVERIFY(!map.focusClickGuard());

    // The next press draws like any other.
    QTest::mouseClick(canvas, Qt::LeftButton, Qt::NoModifier, page.center());
    QCOMPARE(added.count(), 1);
    QCOMPARE(used.count(), 1);
}

void WebtoonSourceMapTest::theFullViewFitsThePageNotTheWidth()
{
    WebtoonSourceMap map;
    map.resize(300, 800);
    map.setFullView(true);
    map.setSourcePages(3, { QSize(200, 1000), QSize(200, 1000), QSize(200, 1000) });
    map.setBands({ band(0, 0, 900) });
    map.show();
    QVERIFY(map.showsWholeBook());

    // Fit page: the page is on screen whole, centred, not stretched to the
    // reader's width. The three pages of the book are all laid out.
    map.setDisplayFit(WebtoonSourceMap::DisplayFit::Page);
    const QRect page = map.pageRect(0);
    QVERIFY(!page.isEmpty());
    QVERIFY(page.width() < map.contentWidth());
    QVERIFY(page.left() > 0);
    QVERIFY(!map.pageRect(2).isEmpty());

    // Fit width: the page uses the reader area.
    map.setDisplayFit(WebtoonSourceMap::DisplayFit::Width);
    QVERIFY(map.pageRect(0).width() >= map.contentWidth() - 40);

    // 100%: the stored width of the page.
    map.setDisplayFit(WebtoonSourceMap::DisplayFit::FullSize);
    QCOMPARE(map.pageRect(0).width(), 200);

    // Zoom multiplies the fit.
    map.setDisplayFit(WebtoonSourceMap::DisplayFit::Page);
    const int fitted = map.pageRect(0).width();
    map.setDisplayZoom(200);
    QCOMPARE(map.pageRect(0).width(), fitted * 2);
    map.setDisplayZoom(100);
    QCOMPARE(map.pageRect(0).width(), fitted);
}

void WebtoonSourceMapTest::aTallStripWindowsTheBookAroundTheBand()
{
    // Given a book too tall for one canvas, shown as the strip beside the page,
    // when the strip lays out the band on screen,
    // Then only the pages a canvas of that size can hold are laid out, and the
    // ones outside the window come back when the strip is asked to show them.
    WebtoonSourceMap map;
    map.resize(300, 800);
    map.setSourcePages(3, { QSize(200, 5000000), QSize(200, 5000000), QSize(200, 5000000) });
    map.setBands({ band(1, 0, 4000000) }, true, true);
    map.show();

    QVERIFY(!map.pageRect(1).isEmpty());
    QVERIFY(map.pageRect(2).isEmpty());

    map.scrollToPage(2);
    QVERIFY(!map.pageRect(2).isEmpty());
    QVERIFY(map.pageRect(0).isEmpty());
}

void WebtoonSourceMapTest::aPageTurnPutsThePageAtTheTop()
{
    WebtoonSourceMap map;
    map.resize(300, 800);
    map.setFullView(true);
    map.setSourcePages(3, { QSize(200, 1000), QSize(200, 1000), QSize(200, 1000) });
    map.setBands({ band(0, 0, 900) });
    map.show();
    map.setDisplayFit(WebtoonSourceMap::DisplayFit::Page);
    QTRY_VERIFY(!map.pageRect(2).isEmpty());

    map.scrollToPage(2);
    QCOMPARE(map.scrollOffset(), map.pageRect(2).top());
    QCOMPARE(map.visiblePageRange().first, 2);

    map.scrollToPage(0);
    QCOMPARE(map.scrollOffset(), map.pageRect(0).top());
    QCOMPARE(map.visiblePageRange().first, 0);
}

void WebtoonSourceMapTest::onlyThePagesOnScreenKeepTheirImages()
{
    WebtoonSourceMap map;
    map.resize(300, 800);
    map.setFullView(true);
    map.setSourcePages(5, { QSize(200, 1000), QSize(200, 1000), QSize(200, 1000), QSize(200, 1000), QSize(200, 1000) });
    map.setBands({ band(0, 0, 900) });
    map.show();
    for (int page = 0; page < 5; ++page) {
        map.setPageImage(page, whitePage(200, 1000));
    }
    QVERIFY(map.hasPageImage(4));

    // The band of the session is kept even when it is outside the window.
    map.retainPageImages(2, 3);
    QVERIFY(map.hasPageImage(0));
    QVERIFY(map.hasPageImage(2));
    QVERIFY(map.hasPageImage(3));
    QVERIFY(!map.hasPageImage(4));
}

void WebtoonSourceMapTest::theWholePagePaintsItsOwnGroundAndTouches()
{
    WebtoonSourceMap map;
    map.resize(300, 800);
    map.setFullView(true);
    map.setGroundColor(QColor(20, 90, 40));
    map.setSourcePages(3, { QSize(200, 1000), QSize(200, 1000), QSize(200, 1000) });
    map.setDisplayReferencePage(0);
    map.setPageImage(0, whitePage(200, 1000));
    map.setPageImage(1, whitePage(200, 1000));
    map.setBands({ band(0, 0, 900) });
    map.show();
    map.setDisplayFit(WebtoonSourceMap::DisplayFit::Page);
    QTRY_VERIFY(!map.pageRect(1).isEmpty());

    // A book read continuously: the pages touch, with no band between them.
    QCOMPARE(map.pageRect(1).top(), map.pageRect(0).bottom() + 1);

    // Beside the centred page the view paints its own ground, never the reader's
    // page or a previous frame.
    const QImage image = map.grab().toImage();
    const QRect page = map.pageRect(0);
    QVERIFY(page.left() > 4);
    QCOMPARE(image.pixelColor(2, 40), QColor(20, 90, 40));
    QVERIFY(luma(image.pixelColor(page.center().x(), 40)) > 200);
}

void WebtoonSourceMapTest::theFitDoesNotFollowTheSlice()
{
    WebtoonSourceMap map;
    map.resize(300, 800);
    map.setFullView(true);
    map.setSourcePages(2, { QSize(200, 1000), QSize(400, 500) });
    map.setDisplayReferencePage(0);
    map.setBands({ band(0, 0, 900) });
    map.show();
    map.setDisplayFit(WebtoonSourceMap::DisplayFit::Page);
    const int width = map.displayedPageWidth();
    QVERIFY(width > 0);

    // Scrolling lands the session on a page of another shape. The book must not
    // be re-measured: only the page the view opened on decides the fit.
    map.setBands({ band(1, 0, 400) }, false);
    QCOMPARE(map.displayedPageWidth(), width);
    QCOMPARE(map.pageWidth(), width);
}

void WebtoonSourceMapTest::theSamePagesAreNotLaidOutAgain()
{
    // A save or a marks step refreshes the strip with the same book; only a page
    // that really changed may cost a layout pass (W126).
    WebtoonSourceMap map;
    map.resize(300, 800);
    const QVector<QSize> sizes { QSize(200, 1000), QSize(200, 500) };
    map.setSourcePages(2, sizes);

    const int builds = map.layoutBuilds();
    map.setSourcePages(2, sizes);
    QCOMPARE(map.layoutBuilds(), builds);

    // A page whose stored size changed is a different layout.
    map.setSourcePages(2, { QSize(200, 1000), QSize(200, 900) });
    QCOMPARE(map.layoutBuilds(), builds + 1);

    // So is another book.
    map.setSourcePages(3, sizes);
    QCOMPARE(map.layoutBuilds(), builds + 2);

    // The band is laid out for the bands it shows: setting the same one again
    // (a save refreshes the strip this way) is not a new layout either.
    map.setBands({ band(0, 0, 900) });
    const int bandBuilds = map.layoutBuilds();
    map.setBands({ band(0, 0, 900) });
    QCOMPARE(map.layoutBuilds(), bandBuilds);
    map.setBands({ band(0, 100, 900) });
    QCOMPARE(map.layoutBuilds(), bandBuilds + 1);
}

void WebtoonSourceMapTest::anImageWithAKnownSizeOnlyRepaintsTheStrip()
{
    // An image arriving is not a layout change while the page's stored size is
    // known; only a page whose height the image is the first to provide needs
    // the strip laid out again.
    WebtoonSourceMap map;
    map.resize(300, 800);
    const QVector<QSize> sizes { QSize(200, 1000), QSize(200, 500) };
    map.setSourcePages(2, sizes);
    const int builds = map.layoutBuilds();
    map.setPageImage(0, whitePage(200, 1000));
    QCOMPARE(map.layoutBuilds(), builds);
    map.setPageImage(0, greenPage(200, 1000));
    QCOMPARE(map.layoutBuilds(), builds);

    map.setSourcePages(2, { QSize(), QSize() });
    const int unknownBuilds = map.layoutBuilds();
    map.setPageImage(1, whitePage(200, 1000));
    QCOMPARE(map.layoutBuilds(), unknownBuilds + 1);
    map.setPageImage(1, greenPage(200, 1000));
    QCOMPARE(map.layoutBuilds(), unknownBuilds + 1);
    map.setPageImage(1, greenPage(200, 1200));
    QCOMPARE(map.layoutBuilds(), unknownBuilds + 2);
}

QTEST_MAIN(WebtoonSourceMapTest)

#include "main.moc"

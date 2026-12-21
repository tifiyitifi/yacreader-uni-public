#include "webtoon/webtoon_cut_overlay.h"

#include <QApplication>
#include <QContextMenuEvent>
#include <QImage>
#include <QSignalSpy>
#include <QtTest>

using namespace Webtoon;

namespace {

CutRegion region(int page, int top, int bottom, bool userLine = false, bool discarded = false)
{
    CutRegion value;
    value.page = page;
    value.top = top;
    value.bottom = bottom;
    value.topIsUserLine = userLine;
    value.discarded = discarded;
    return value;
}

// A 200 x 400 window on a page of 1000 rows, with the 24 px overhang the
// setting defaults to: one stored row is 0.4 widget pixels, so a click at y is
// the row y / 0.4.
void prepare(WebtoonCutOverlay &overlay, const QVector<CutRegion> &regions, int page = 0, int pageHeight = 1000)
{
    overlay.resize(248, 400);
    overlay.setPage(page, pageHeight);
    overlay.setRowWindow(0, 0.4);
    overlay.setOverhang(24);
    overlay.setRegions(regions);
    QVector<int> automatic;
    QVector<int> user;
    for (const CutRegion &entry : regions) {
        if (entry.top <= 0) {
            continue;
        }
        if (entry.topIsUserLine) {
            user.append(int(entry.top));
        } else {
            automatic.append(int(entry.top));
        }
    }
    overlay.setLines(automatic, { }, user);
    overlay.setDrawingEnabled(true);
    overlay.show();
}

const QVector<CutRegion> twoBands()
{
    return { region(0, 0, 400), region(0, 400, 1000) };
}

} // namespace

class WebtoonCutOverlayTest : public QObject
{
    Q_OBJECT
private slots:
    void aClickAddsALineUnderThePointer();
    void aClickOnAUserLineSelectsIt();
    void aClickOnAMachineLineSelectsIt();
    void aClickOnAnExistingCutIsNotAdded();
    void aClickAtThePageStartIsNotALine();
    void theRightClickTogglesTheRegionUnderThePointer();
    void theRightClickAsksForACompressedBandBack();
    void theRightClickReportsTheLineUnderThePointer();
    void theRightClickReportsTheRegionUnderThePointer();
    void theRightClickReportsACompressedBand();
    void theRightClickStillAsksForTheMenuWhenDrawingIsOff();
    void aDragAddsTheLineAtTheReleaseRow();
    void thePreviewLineFollowsTheDrag();
    void aLineOnAnExistingCutIsNotAdded();
    void drawingDisabledIgnoresThePointer();
    void theLineOverhangsThePicture();
    void theOverhangStaysInItsRange();
    void anotherPagesRegionsAreNotATarget();
    void aDroppedRegionKeepsItsPicture();
    void aCompressedBandKeepsItsPicture();
    void theLinesAtTheSliceEdgesStayVisible();
    void theSelectedLineIsMarkedInTheMargins();
    void aSelectedLineIsShownOnlyInTheBandThatHoldsIt();
    void thePageFrameShowsTheEditingState();
    void theFrameCanLeaveAnEdgeToTheBandBelow();
    void aSeamMarksTheJunctionBetweenTwoPages();
    void theFirstPressAfterTheWindowComesBackOnlyFocuses();
};

void WebtoonCutOverlayTest::aClickAddsALineUnderThePointer()
{
    WebtoonCutOverlay overlay;
    prepare(overlay, twoBands());
    QSignalSpy added(&overlay, &WebtoonCutOverlay::cutRequested);
    QSignalSpy toggled(&overlay, &WebtoonCutOverlay::discardToggled);

    // Row 250, inside the upper region: a click is a line there, not a region
    // switch. It is selected straight away, so it can be dragged or deleted.
    QTest::mouseClick(&overlay, Qt::LeftButton, Qt::NoModifier, QPoint(124, 100));

    QCOMPARE(added.count(), 1);
    QCOMPARE(added.at(0).at(0).toInt(), 0);
    QCOMPARE(added.at(0).at(1).toInt(), 250);
    QCOMPARE(toggled.count(), 0);
    QCOMPARE(overlay.selectedLine(), 250);
    QCOMPARE(overlay.pendingRow(), -1);
}

void WebtoonCutOverlayTest::aClickOnAUserLineSelectsIt()
{
    WebtoonCutOverlay overlay;
    prepare(overlay, { region(0, 0, 400), region(0, 400, 1000, true) });
    QSignalSpy selected(&overlay, &WebtoonCutOverlay::lineSelected);
    QSignalSpy toggled(&overlay, &WebtoonCutOverlay::discardToggled);
    QSignalSpy added(&overlay, &WebtoonCutOverlay::cutRequested);

    // Row 400, the boundary the reader drew.
    QTest::mouseClick(&overlay, Qt::LeftButton, Qt::NoModifier, QPoint(124, 160));

    QCOMPARE(selected.count(), 1);
    QCOMPARE(selected.at(0).at(0).toInt(), 0);
    QCOMPARE(selected.at(0).at(1).toInt(), 400);
    QCOMPARE(overlay.selectedLine(), 400);
    QCOMPARE(toggled.count(), 0);
    QCOMPARE(added.count(), 0);
}

void WebtoonCutOverlayTest::aClickOnAMachineLineSelectsIt()
{
    WebtoonCutOverlay overlay;
    prepare(overlay, twoBands());
    QSignalSpy selected(&overlay, &WebtoonCutOverlay::lineSelected);
    QSignalSpy added(&overlay, &WebtoonCutOverlay::cutRequested);

    // The machine cut at row 400 is a line like any other: it is selected, so it
    // can be dragged, turned off or deleted.
    QTest::mouseClick(&overlay, Qt::LeftButton, Qt::NoModifier, QPoint(124, 160));

    QCOMPARE(selected.count(), 1);
    QCOMPARE(selected.at(0).at(1).toInt(), 400);
    QCOMPARE(overlay.selectedLine(), 400);
    QCOMPARE(added.count(), 0);
}

void WebtoonCutOverlayTest::aClickOnAnExistingCutIsNotAdded()
{
    WebtoonCutOverlay overlay;
    prepare(overlay, twoBands());
    QSignalSpy added(&overlay, &WebtoonCutOverlay::cutRequested);

    // Row 400 already ends the page above it; a line there would change nothing.
    // The click selects that line instead of stacking a second one.
    QTest::mouseClick(&overlay, Qt::LeftButton, Qt::NoModifier, QPoint(124, 160));

    QCOMPARE(added.count(), 0);
    QCOMPARE(overlay.selectedLine(), 400);
}

void WebtoonCutOverlayTest::aClickAtThePageStartIsNotALine()
{
    WebtoonCutOverlay overlay;
    prepare(overlay, twoBands());
    QSignalSpy added(&overlay, &WebtoonCutOverlay::cutRequested);

    // Row 0 is the start of the file page: a boundary there has no line of its
    // own, and the layer would refuse it.
    QTest::mouseClick(&overlay, Qt::LeftButton, Qt::NoModifier, QPoint(124, 0));

    QCOMPARE(added.count(), 0);
}

void WebtoonCutOverlayTest::theRightClickTogglesTheRegionUnderThePointer()
{
    WebtoonCutOverlay overlay;
    prepare(overlay, twoBands());
    QSignalSpy toggled(&overlay, &WebtoonCutOverlay::discardToggled);

    // The right button is where keeping and dropping a region lives now that the
    // left button adds lines.
    overlay.requestRegionToggle(250);

    QCOMPARE(toggled.count(), 1);
    QCOMPARE(toggled.at(0).at(0).toInt(), 0);
    QCOMPARE(toggled.at(0).at(1).toInt(), 0);
    QCOMPARE(toggled.at(0).at(2).toInt(), 400);
}

void WebtoonCutOverlayTest::theRightClickAsksForACompressedBandBack()
{
    WebtoonCutOverlay overlay;
    prepare(overlay, { region(0, 0, 400), region(0, 700, 1000) });
    overlay.setCompressedRanges(0, { qMakePair(400, 700) });
    QSignalSpy compressed(&overlay, &WebtoonCutOverlay::compressedToggled);
    QSignalSpy toggled(&overlay, &WebtoonCutOverlay::discardToggled);

    // Row 500 is the blank the automatic cut compressed: asking for it back is
    // not the same mark as dropping a region.
    overlay.requestRegionToggle(500);

    QCOMPARE(compressed.count(), 1);
    QCOMPARE(compressed.at(0).at(0).toInt(), 0);
    QCOMPARE(compressed.at(0).at(1).toInt(), 400);
    QCOMPARE(compressed.at(0).at(2).toInt(), 700);
    QCOMPARE(toggled.count(), 0);
}

void WebtoonCutOverlayTest::theRightClickReportsTheLineUnderThePointer()
{
    WebtoonCutOverlay overlay;
    prepare(overlay, { region(0, 0, 400), region(0, 400, 1000, true) });

    Webtoon::MenuContext received;
    bool got = false;
    int selectedRow = -1;
    connect(&overlay, &WebtoonCutOverlay::contextMenuRequested, this,
            [&](const Webtoon::MenuContext &context, const QPoint &) {
                received = context;
                got = true;
            });
    connect(&overlay, &WebtoonCutOverlay::lineSelected, this, [&](int, int row) { selectedRow = row; });

    // Row 400 is the boundary the reader drew: the menu acts on that line, and
    // the line is selected the way a left click selects it.
    const QPoint pos(124, 160);
    QContextMenuEvent event(QContextMenuEvent::Mouse, pos, overlay.mapToGlobal(pos));
    QApplication::sendEvent(&overlay, &event);

    QVERIFY(got);
    QCOMPARE(received.page, 0);
    QCOMPARE(received.row, 400);
    QCOMPARE(received.lineRow, 400);
    QCOMPARE(received.lineKind, 2);
    QVERIFY(received.drawable);
    QVERIFY(!received.onRegion);
    QCOMPARE(selectedRow, 400);
    QCOMPARE(overlay.selectedLine(), 400);
}

void WebtoonCutOverlayTest::theRightClickReportsTheRegionUnderThePointer()
{
    WebtoonCutOverlay overlay;
    prepare(overlay, twoBands());

    Webtoon::MenuContext received;
    bool got = false;
    connect(&overlay, &WebtoonCutOverlay::contextMenuRequested, this,
            [&](const Webtoon::MenuContext &context, const QPoint &) {
                received = context;
                got = true;
            });

    // Row 250 has no line of its own: the region is the target.
    const QPoint pos(124, 100);
    QContextMenuEvent event(QContextMenuEvent::Mouse, pos, overlay.mapToGlobal(pos));
    QApplication::sendEvent(&overlay, &event);

    QVERIFY(got);
    QCOMPARE(received.row, 250);
    QCOMPARE(received.lineKind, -1);
    QVERIFY(received.onRegion);
    QCOMPARE(received.regionTop, 0);
    QCOMPARE(received.regionBottom, 400);
    QVERIFY(!received.regionDiscarded);
    QVERIFY(!received.onCompressedBand);
}

void WebtoonCutOverlayTest::theRightClickReportsACompressedBand()
{
    WebtoonCutOverlay overlay;
    prepare(overlay, { region(0, 0, 400), region(0, 700, 1000) });
    overlay.setCompressedRanges(0, { qMakePair(400, 700) });

    Webtoon::MenuContext received;
    bool got = false;
    connect(&overlay, &WebtoonCutOverlay::contextMenuRequested, this,
            [&](const Webtoon::MenuContext &context, const QPoint &) {
                received = context;
                got = true;
            });

    // Row 500 is the blank the automatic cut compressed, not a region of the
    // layer: asking for it back is its own entry.
    const QPoint pos(124, 200);
    QContextMenuEvent event(QContextMenuEvent::Mouse, pos, overlay.mapToGlobal(pos));
    QApplication::sendEvent(&overlay, &event);

    QVERIFY(got);
    QCOMPARE(received.row, 500);
    QVERIFY(received.onCompressedBand);
    QCOMPARE(received.compressedTop, 400);
    QCOMPARE(received.compressedBottom, 700);
    QVERIFY(!received.onRegion);
}

void WebtoonCutOverlayTest::theRightClickStillAsksForTheMenuWhenDrawingIsOff()
{
    WebtoonCutOverlay overlay;
    prepare(overlay, twoBands());
    overlay.setDrawingEnabled(false);

    Webtoon::MenuContext received;
    bool got = false;
    connect(&overlay, &WebtoonCutOverlay::contextMenuRequested, this,
            [&](const Webtoon::MenuContext &context, const QPoint &) {
                received = context;
                got = true;
            });

    // A turned page cannot be edited, but the session's own commands (save,
    // leave) still have to be reachable from the page.
    const QPoint pos(124, 100);
    QContextMenuEvent event(QContextMenuEvent::Mouse, pos, overlay.mapToGlobal(pos));
    QApplication::sendEvent(&overlay, &event);

    QVERIFY(got);
    QVERIFY(!received.drawable);
    QCOMPARE(received.lineKind, -1);
    QVERIFY(!received.onRegion);
    QVERIFY(!received.onCompressedBand);
}

void WebtoonCutOverlayTest::aDragAddsTheLineAtTheReleaseRow()
{
    WebtoonCutOverlay overlay;
    prepare(overlay, twoBands());
    QSignalSpy added(&overlay, &WebtoonCutOverlay::cutRequested);
    QSignalSpy toggled(&overlay, &WebtoonCutOverlay::discardToggled);

    QTest::mousePress(&overlay, Qt::LeftButton, Qt::NoModifier, QPoint(124, 100));
    QTest::mouseMove(&overlay, QPoint(124, 200), 10);
    QTest::mouseRelease(&overlay, Qt::LeftButton, Qt::NoModifier, QPoint(124, 200));

    QCOMPARE(added.count(), 1);
    QCOMPARE(added.at(0).at(0).toInt(), 0);
    QCOMPARE(added.at(0).at(1).toInt(), 500);
    QCOMPARE(toggled.count(), 0);
}

void WebtoonCutOverlayTest::thePreviewLineFollowsTheDrag()
{
    WebtoonCutOverlay overlay;
    prepare(overlay, twoBands());

    QTest::mousePress(&overlay, Qt::LeftButton, Qt::NoModifier, QPoint(124, 100));
    QCOMPARE(overlay.pendingRow(), 250);

    QTest::mouseMove(&overlay, QPoint(124, 200), 10);
    QCOMPARE(overlay.pendingRow(), 500);
    QCOMPARE(overlay.lineForRow(overlay.pendingRow()).y1(), 200.0);

    // Esc is the reader's, through `cancelPreview`.
    overlay.cancelPreview();
    QCOMPARE(overlay.pendingRow(), -1);

    QTest::mouseRelease(&overlay, Qt::LeftButton, Qt::NoModifier, QPoint(124, 200));
}

void WebtoonCutOverlayTest::aLineOnAnExistingCutIsNotAdded()
{
    WebtoonCutOverlay overlay;
    prepare(overlay, twoBands());
    QSignalSpy added(&overlay, &WebtoonCutOverlay::cutRequested);

    // Row 400 already ends the page above it; a line there would change nothing.
    QTest::mousePress(&overlay, Qt::LeftButton, Qt::NoModifier, QPoint(124, 100));
    QTest::mouseMove(&overlay, QPoint(124, 160), 10);
    QTest::mouseRelease(&overlay, Qt::LeftButton, Qt::NoModifier, QPoint(124, 160));

    QCOMPARE(added.count(), 0);
}

void WebtoonCutOverlayTest::drawingDisabledIgnoresThePointer()
{
    WebtoonCutOverlay overlay;
    prepare(overlay, twoBands());
    overlay.setDrawingEnabled(false);
    QSignalSpy added(&overlay, &WebtoonCutOverlay::cutRequested);
    QSignalSpy removed(&overlay, &WebtoonCutOverlay::cutRemoved);
    QSignalSpy toggled(&overlay, &WebtoonCutOverlay::discardToggled);

    QTest::mouseClick(&overlay, Qt::LeftButton, Qt::NoModifier, QPoint(124, 100));
    QTest::mousePress(&overlay, Qt::LeftButton, Qt::NoModifier, QPoint(124, 100));
    QTest::mouseMove(&overlay, QPoint(124, 220), 10);
    QTest::mouseRelease(&overlay, Qt::LeftButton, Qt::NoModifier, QPoint(124, 220));
    overlay.requestRegionToggle(250);

    QCOMPARE(added.count(), 0);
    QCOMPARE(removed.count(), 0);
    QCOMPARE(toggled.count(), 0);
    QCOMPARE(overlay.pendingRow(), -1);
    QCOMPARE(overlay.selectedLine(), -1);
}

void WebtoonCutOverlayTest::theLineOverhangsThePicture()
{
    WebtoonCutOverlay overlay;
    prepare(overlay, twoBands());

    // The widget is the page grown by the overhang, and the page is what is
    // left in the middle. The line uses the whole widget, so it sticks out on
    // both sides of the drawing.
    QCOMPARE(overlay.pageRect(), QRect(24, 0, 200, 400));
    const QLineF line = overlay.lineForRow(400);
    QCOMPARE(line.x1(), 0.0);
    QCOMPARE(line.x2(), 248.0);
    QCOMPARE(line.y1(), 160.0);

    overlay.setOverhang(10);
    QCOMPARE(overlay.pageRect(), QRect(10, 0, 228, 400));
    QCOMPARE(overlay.lineForRow(400).x2(), 248.0);
}

void WebtoonCutOverlayTest::theOverhangStaysInItsRange()
{
    WebtoonCutOverlay overlay;
    prepare(overlay, twoBands());

    overlay.setOverhang(-20);
    QCOMPARE(overlay.overhang(), 0);
    QCOMPARE(overlay.pageRect(), QRect(0, 0, 248, 400));

    overlay.setOverhang(9000);
    QCOMPARE(overlay.overhang(), 200);
    QCOMPARE(overlay.pageRect().width(), 0);
}

void WebtoonCutOverlayTest::anotherPagesRegionsAreNotATarget()
{
    WebtoonCutOverlay overlay;
    prepare(overlay, { region(1, 0, 400), region(1, 400, 1000, true) });
    QSignalSpy removed(&overlay, &WebtoonCutOverlay::cutRemoved);
    QSignalSpy toggled(&overlay, &WebtoonCutOverlay::discardToggled);
    QSignalSpy added(&overlay, &WebtoonCutOverlay::cutRequested);

    // A region of another page is not a region to toggle. A click still adds a
    // line on the page this overlay shows: the page under it is what the pointer
    // names.
    overlay.requestRegionToggle(250);
    QCOMPARE(toggled.count(), 0);

    QTest::mouseClick(&overlay, Qt::LeftButton, Qt::NoModifier, QPoint(124, 100));

    QCOMPARE(toggled.count(), 0);
    QCOMPARE(removed.count(), 0);
    QCOMPARE(added.count(), 1);
}

void WebtoonCutOverlayTest::aDroppedRegionKeepsItsPicture()
{
    WebtoonCutOverlay overlay;
    prepare(overlay, { region(0, 0, 400), region(0, 400, 1000, false, true) });

    const QImage image = overlay.grab().toImage();
    QVERIFY(!image.isNull());
    // Row 150 is kept, row 500 is dropped: only the second one is marked, with a
    // wash light enough to read the drawing through it (W14).
    QCOMPARE(image.pixelColor(54, 60).alpha(), 0);
    const QColor dropped = image.pixelColor(54, 200);
    QVERIFY(dropped.alpha() > 0);
    QVERIFY(dropped.alpha() <= 30);
    // The edge of the range is outlined, so the mark is seen even on a dark page.
    int outline = 0;
    for (int x = 24; x < 224; ++x) {
        for (int y = 158; y <= 162; ++y) {
            if (image.pixelColor(x, y).alpha() > 150) {
                ++outline;
            }
        }
    }
    QVERIFY(outline > 50);
}

void WebtoonCutOverlayTest::aCompressedBandKeepsItsPicture()
{
    WebtoonCutOverlay overlay;
    prepare(overlay, { region(0, 0, 400), region(0, 700, 1000) });
    overlay.setCompressedRanges(0, { qMakePair(400, 700) });

    const QImage image = overlay.grab().toImage();
    QVERIFY(!image.isNull());
    // Row 550 is the blank the automatic cut compressed: it carries the same
    // badge a dropped range carries, in grey, instead of the red minus of a
    // region the reader dropped. The disc is opaque, the wash is the same
    // neutral grey with a light alpha so the drawing under it stays readable
    // (W65); neither is red.
    int disc = 0;
    int wash = 0;
    for (int y = 0; y < image.height(); ++y) {
        for (int x = 0; x < image.width(); ++x) {
            const QColor pixel = image.pixelColor(x, y);
            const int lightest = qMax(pixel.red(), qMax(pixel.green(), pixel.blue()));
            const int darkest = qMin(pixel.red(), qMin(pixel.green(), pixel.blue()));
            if (pixel.red() < 120 || pixel.red() > 160 || lightest - darkest > 16) {
                continue;
            }
            if (pixel.alpha() > 200) {
                ++disc;
            } else if (pixel.alpha() > 5 && pixel.alpha() <= 30) {
                ++wash;
            }
        }
    }
    QVERIFY(disc > 200);
    QVERIFY(wash > 200);

    // The kept region above it is untouched.
    QCOMPARE(image.pixelColor(54, 40).alpha(), 0);
}

void WebtoonCutOverlayTest::thePageFrameShowsTheEditingState()
{
    WebtoonCutOverlay overlay;
    overlay.resize(248, 200);
    overlay.setPage(0, 1000);
    overlay.setRowWindow(0, 0.2);
    overlay.setOverhang(24);
    overlay.setLines({ }, { }, { });
    overlay.setDrawingEnabled(true);
    overlay.show();

    // The frame is on the page edge, a pixel inside the overhang.
    QImage image = overlay.grab().toImage();
    int framePixels = 0;
    for (int x = 20; x <= 28; ++x) {
        if (image.pixelColor(x, 100).alpha() > 0) {
            ++framePixels;
        }
    }
    QVERIFY2(framePixels > 0, "the page frame is not painted while the editor is on");

    overlay.setDrawingEnabled(false);
    image = overlay.grab().toImage();
    framePixels = 0;
    for (int x = 20; x <= 28; ++x) {
        if (image.pixelColor(x, 100).alpha() > 0) {
            ++framePixels;
        }
    }
    QCOMPARE(framePixels, 0);
}

void WebtoonCutOverlayTest::theLinesAtTheSliceEdgesStayVisible()
{
    // A slice whose first and last rows are cut lines: 603..838 is a window of
    // 235 widget pixels, so the two lines land on y=0 and y=235. Both are rows
    // the reader must see, and a two-pixel pen on the widget edge used to lose
    // half of the top line and all of the bottom one.
    WebtoonCutOverlay overlay;
    overlay.resize(248, 235);
    overlay.setPage(0, 1000);
    overlay.setRowWindow(603, 1.0);
    overlay.setOverhang(24);
    overlay.setLines({ }, { }, { 603, 838 });
    overlay.show();

    const QImage image = overlay.grab().toImage();
    const QColor line = overlay.cutColor();
    const auto isLine = [&line](const QColor &pixel) {
        return qAbs(pixel.red() - line.red()) <= 60 && qAbs(pixel.green() - line.green()) <= 60 &&
                qAbs(pixel.blue() - line.blue()) <= 60;
    };
    const auto countInRows = [&](int first, int last) {
        int painted = 0;
        for (int y = first; y <= last; ++y) {
            for (int x = 24; x < 224; ++x) {
                if (isLine(image.pixelColor(x, y))) {
                    ++painted;
                }
            }
        }
        return painted;
    };
    QVERIFY2(countInRows(0, 3) > 100, "the line on the first row of the slice is clipped");
    QVERIFY2(countInRows(231, 234) > 100, "the line on the last row of the slice is clipped");

    // A row in the middle is still where its row says it is.
    QCOMPARE(overlay.yForRow(700), 97.0);
}

void WebtoonCutOverlayTest::theSelectedLineIsMarkedInTheMargins()
{
    // W91, 0046: the selection is a shape, not a thicker line. A casing under
    // the accent core reads on the drawing, and the two handles sit in the
    // margins outside the page.
    WebtoonCutOverlay overlay;
    prepare(overlay, { region(0, 0, 400), region(0, 400, 1000, true) });
    overlay.setSelectedLine(0, 400);

    const QImage image = overlay.grab().toImage();
    const QColor line = overlay.cutColor();
    const auto isLine = [&line](const QColor &pixel) {
        return qAbs(pixel.red() - line.red()) <= 60 && qAbs(pixel.green() - line.green()) <= 60 &&
                qAbs(pixel.blue() - line.blue()) <= 60;
    };
    const int y = int(overlay.yForRow(400));
    const int away = int(overlay.yForRow(200));
    QVERIFY(y > 4 && y < overlay.height() - 4);

    // An unselected row has nothing in the margins; the selected one has a
    // handle at each side.
    QCOMPARE(image.pixelColor(12, away).alpha(), 0);
    QVERIFY2(isLine(image.pixelColor(12, y)), "the left handle is not in the margin");
    QVERIFY2(isLine(image.pixelColor(overlay.width() - 12, y)), "the right handle is not in the margin");

    // The casing is wider than the line: two pixels below the core still have
    // paint, which a plain line does not.
    QVERIFY(image.pixelColor(100, y + 2).alpha() > 0);
    QCOMPARE(image.pixelColor(100, away + 2).alpha(), 0);

    // The pointer says the line can be dragged, and the page says where a click
    // would add one.
    QTest::mouseMove(&overlay, QPoint(100, y));
    QCOMPARE(overlay.cursor().shape(), Qt::SizeVerCursor);
    QTest::mouseMove(&overlay, QPoint(100, away));
    QCOMPARE(overlay.cursor().shape(), Qt::CrossCursor);
}

void WebtoonCutOverlayTest::aSelectedLineIsShownOnlyInTheBandThatHoldsIt()
{
    // A gap page stacks several bands of one file page, grown away from each
    // other by the blank the automatic cut dropped. The viewer routes the
    // selection to every overlay of that page; only the band whose rows hold the
    // row may mark it, and the others must not pin it to their edge.
    const auto band = [](WebtoonCutOverlay &overlay, int firstRow, qreal pixelsPerRow, int height) {
        overlay.resize(248, height);
        overlay.setPage(57, 10082);
        overlay.setRowWindow(firstRow, pixelsPerRow);
        overlay.setOverhang(24);
        overlay.setLines({ }, { }, { 2942 });
        overlay.setDrawingEnabled(true);
        overlay.show();
    };

    WebtoonCutOverlay upper;
    band(upper, 2900, 0.5, 120);
    WebtoonCutOverlay lower;
    band(lower, 3108, 1.0, 84);

    upper.setSelectedLine(57, 2942);
    lower.setSelectedLine(57, 2942);

    QCOMPARE(upper.selectedLine(), 2942);
    QCOMPARE(lower.selectedLine(), -1);

    // The casing and the handles would sit on the top edge of a band that does
    // not hold the row; nothing of the selection may be painted there.
    const QImage lowerImage = lower.grab().toImage();
    for (const int x : { 12, lower.width() - 12 }) {
        QCOMPARE(lowerImage.pixelColor(x, 6).alpha(), 0);
    }

    // The same overlay is reused for another band: a selection made while its
    // window held the row is not painted after the window has moved away.
    WebtoonCutOverlay reused;
    band(reused, 2942, 1.0, 84);
    reused.setSelectedLine(57, 2942);
    QCOMPARE(reused.selectedLine(), 2942);
    reused.setRowWindow(3108, 1.0);

    const QImage reusedImage = reused.grab().toImage();
    for (const int x : { 12, reused.width() - 12 }) {
        QCOMPARE(reusedImage.pixelColor(x, 6).alpha(), 0);
    }
}

void WebtoonCutOverlayTest::theFrameCanLeaveAnEdgeToTheBandBelow()
{
    WebtoonCutOverlay overlay;
    overlay.resize(248, 200);
    overlay.setPage(0, 1000);
    overlay.setRowWindow(0, 0.2);
    overlay.setOverhang(24);
    overlay.setLines({ }, { }, { });
    overlay.setDrawingEnabled(true);
    overlay.show();

    // A band that is not the last one of a joined slice does not draw the
    // bottom edge: the page keeps one frame, and no second line lands on the
    // junction.
    overlay.setFrameEdges(true, false, true, true);
    QImage image = overlay.grab().toImage();
    int topPixels = 0;
    for (int y = 0; y <= 2; ++y) {
        topPixels += image.pixelColor(100, y).alpha() > 0 ? 1 : 0;
    }
    QVERIFY(topPixels > 0);
    QCOMPARE(image.pixelColor(100, 199).alpha(), 0);
    QVERIFY(image.pixelColor(24, 100).alpha() > 0);

    // The first band of the slice leaves the top edge out instead.
    overlay.setFrameEdges(false, true, false, false);
    image = overlay.grab().toImage();
    topPixels = 0;
    for (int y = 0; y <= 2; ++y) {
        topPixels += image.pixelColor(100, y).alpha() > 0 ? 1 : 0;
    }
    QCOMPARE(topPixels, 0);
    QVERIFY(image.pixelColor(100, 199).alpha() > 0);
    QCOMPARE(image.pixelColor(24, 100).alpha(), 0);
}

void WebtoonCutOverlayTest::aSeamMarksTheJunctionBetweenTwoPages()
{
    WebtoonCutOverlay overlay;
    overlay.resize(248, 400);
    overlay.setPage(9, 1000);
    overlay.setRowWindow(0, 0.4);
    overlay.setOverhang(24);
    overlay.setLines({ }, { }, { });
    overlay.setDrawingEnabled(true);
    overlay.show();

    QCOMPARE(overlay.seamY(), -1.0);
    overlay.setSeam(QStringLiteral("10│11"));
    QCOMPARE(overlay.seamLabel(), QStringLiteral("10│11"));
    QVERIFY(overlay.seamY() > 0.0);

    // The seam is one line inside the page, not a frame edge: it is dashed, it
    // stops at the page edges, and the page above and below are named on it.
    const QImage image = overlay.grab().toImage();
    const int y = qRound(overlay.seamY());
    int painted = 0;
    int outside = 0;
    for (int x = 0; x < image.width(); ++x) {
        const int alpha = image.pixelColor(x, y).alpha();
        if (x >= overlay.pageRect().left() && x <= overlay.pageRect().right()) {
            painted += alpha > 0 ? 1 : 0;
        } else if (alpha > 0) {
            ++outside;
        }
    }
    QVERIFY2(painted > 20, "the seam is not painted");
    QCOMPARE(outside, 0);

    // A little label sits above the right end of the line.
    int labelPixels = 0;
    const QRect labelArea(overlay.pageRect().right() - 80, y - 24, 80, 20);
    for (int labelY = labelArea.top(); labelY <= labelArea.bottom(); ++labelY) {
        for (int labelX = labelArea.left(); labelX <= labelArea.right(); ++labelX) {
            if (labelY >= 0 && labelY < image.height() && image.pixelColor(labelX, labelY).alpha() > 0) {
                ++labelPixels;
            }
        }
    }
    QVERIFY2(labelPixels > 0, "the seam does not name the two pages");

    overlay.clearSeam();
    QCOMPARE(overlay.seamY(), -1.0);
}

void WebtoonCutOverlayTest::theFirstPressAfterTheWindowComesBackOnlyFocuses()
{
    WebtoonCutOverlay overlay;
    prepare(overlay, twoBands());
    QSignalSpy added(&overlay, &WebtoonCutOverlay::cutRequested);
    QSignalSpy used(&overlay, &WebtoonCutOverlay::focusGuardUsed);

    overlay.setFocusClickGuard(true);
    QTest::mouseClick(&overlay, Qt::LeftButton, Qt::NoModifier, QPoint(124, 100));

    // The press that brings the window back is not a line, and it clears the
    // guard so the next one draws.
    QCOMPARE(added.count(), 0);
    QCOMPARE(used.count(), 1);
    QVERIFY(!overlay.focusClickGuard());
    QCOMPARE(overlay.selectedLine(), -1);

    QTest::mouseClick(&overlay, Qt::LeftButton, Qt::NoModifier, QPoint(124, 100));
    QCOMPARE(added.count(), 1);
    QCOMPARE(used.count(), 1);
    QCOMPARE(overlay.selectedLine(), 250);
}

QTEST_MAIN(WebtoonCutOverlayTest)

#include "main.moc"

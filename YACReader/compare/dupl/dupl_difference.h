#ifndef YACREADER_COMPARE_DUPL_DIFFERENCE_H
#define YACREADER_COMPARE_DUPL_DIFFERENCE_H

#include <QImage>
#include <QRect>
#include <QVector>

namespace YACReader {
namespace Compare {
namespace Dupl {

struct Settings;

// The side of the square both pages are brought into before they are compared. Everything is
// measured in this square; the rectangles are mapped back to the two pages when handed out.
inline constexpr int kDifferenceSide = 512;

// Where the artwork of a page is, in the page's own pixels. `found` is false when the page
// carries nothing to measure (a blank page): the rectangle is then the whole page.
struct ContentBox {
    QRect rect;
    bool found = false;
};

// A page cropped to its artwork and stretched to the square, in grey: the aspect of the
// artwork is not kept, which is what makes two crops comparable. It is kDifferenceSide square.
struct NormalizedPage {
    QImage gray;
    ContentBox content;
};

// The bounding box of the ink of a page, in the page's pixels. Stray marks and page numbers
// are trimmed by ink mass, so a speck cannot move the box and misalign the whole page.
ContentBox pageContentBox(const QImage &page);
NormalizedPage normalizePage(const QImage &page);

// The grey level above which a pixel counts as different, from the 0..100 sensitivity. A
// higher sensitivity means a lower level and more boxes.
int differenceThresholdFor(int sensitivity);

// The 16 px cells of the common square that carry a difference, as a 32 x 32 mask in row-major
// order. A cell is in when at least 8 percent of its pixels are over the threshold: the average
// of the whole cell asks nearly all of it to change, so a strong difference that covers only
// part of the cell was averaged away. Exposed because this rule, and not the shape of the mask,
// is what decides which places get a box.
QVector<quint8> selectedCells(const QVector<quint8> &score, int threshold);

struct Difference {
    // The same places on each page, in that page's own pixels.
    QVector<QRect> leftBoxes;
    QVector<QRect> rightBoxes;
    // How different the two crops are in shape, as a percentage of the left one. The panel says
    // so when it is large: the crop then moves the boxes as much as the artwork does.
    int aspectDriftPercent = 0;
    // False when a page had no pixels at all; everything else is empty then.
    bool measured = false;
};

// Registers the two pages on their artwork, measures what differs, and returns the boxes of
// both pages. Two pages that are not the same page still answer: the boxes are then as many as
// the limit allows, which is the honest answer to "nothing lines up".
Difference measureDifference(const QImage &left, const QImage &right, const Settings &settings);

}
}
}

#endif // YACREADER_COMPARE_DUPL_DIFFERENCE_H

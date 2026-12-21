#include "webtoon_scanner.h"

#include "webtoon_detector.h"

#include <QBuffer>
#include <QImage>
#include <QImageReader>
#include <QMetaObject>
#include <QRunnable>
#include <QThread>

#include <algorithm>
#include <cmath>

namespace Webtoon {
namespace {

// A seam only needs the colour layout of the two bands, so the thumbnails are
// tiny. The width is what is fixed: a tall page keeps its shape, because the
// seam compares the last rows of one page with the first rows of the next one
// and squashing a 1:10 page into a square averages a hundred rows into one.
// The seam is measured on a thumbnail this wide. 192 is the analysis width: at 96
// two soft pictures with the same average grey passed as continuous (the han
// book's pages 7 and 8), and the column profile needs enough slices to see the
// shape of the page.
constexpr int kThumbWidth = 192;

// The content analysis needs more than the seam does: a cut has to land inside
// a panel gutter, which is a small part of the page. 192 pixels wide is enough
// for a 800 pixel page (a stored row is about four analysis rows) and keeps the
// decode of a 10000 pixel strip cheap.
constexpr int kAnalysisWidth = 192;

// The probe strip the edge count is taken over, in stored rows, and how far it
// moves between probes. This is KCC's rule (a strip of width / 80, stepped by
// half) scaled to a fixed analysis width, so a 21-row gutter and a 42-row one
// both survive the measurement instead of being averaged away.
constexpr int kStripRows = 8;
constexpr int kStripStep = 4;

// A pixel is an edge when it differs from its four neighbours by more than this,
// summed. The value is KCC's own threshold (`p > 6` on FIND_EDGES).
constexpr int kEdgeThreshold = 6;

// A strip that has more edge pixels than this share of its area carries a
// drawing. KCC asks for exactly zero; a scan is noisy, so a share is used.
constexpr qreal kMaxEdgeShare = 0.01;

// A step between neighbouring pixels this large is a stroke, not the ringing
// beside one. At the analysis width a hairline is one or two pixels of about two
// hundred levels, while the ringing a JPEG leaves beside a glyph is a few levels
// to twenty. The row ink counts these steps (see `State::ink`) instead of taking
// a share of the columns, because on a 192 pixel wide page one line is under one
// percent and every share threshold misses it.
constexpr int kStrongEdgeStep = 30;

// A row counts as one colour when this share of its pixels is within tolerance
// of the row mean. A line of dialogue, a panel border or a shaded drawing is not.
constexpr qreal kUniformRowShare = 0.9;
constexpr int kRowTolerance = 12;

// A pixel is neutral when its three channels are this close, and paper or ink
// when the whole pixel is near white or near black. A scan's paper is never one
// value and a tinted page is not neutral at all, which is what tells the third
// profile from the dominant colour: a burst drawn as black speed lines around a
// white balloon is paper and ink, and a shaded drawing is neither.
constexpr int kNeutralSpread = 32;
constexpr int kNeutralWhite = 200;
constexpr int kNeutralBlack = 60;

// The built-in text detector. A glyph is a small ink component sitting on a flat
// light fill; the fill is then grown out to the balloon around it. The numbers
// are in analysis pixels (the page is decoded at `kAnalysisWidth`), so they do
// not depend on the size the book was exported at.
constexpr int kTextInk = 150; // grey at or below this is ink (a downscaled stroke is grey)
constexpr int kTextFill = 140; // the lightest a balloon fill may be
// The share of the ring around a line that has to be one fill, percent. The ring
// is what the line sits on; requiring it to be one tone is what keeps a face, a
// coat or a shaded drawing from reading as dialogue, and it replaced the old
// "surrounded by paper" test over the tight glyph box, which threw away every
// line of large, dense text.
constexpr int kTextRingFillShare = 40;
constexpr int kTextFillTolerance = 12; // grey levels of the fill still read as fill
// The reversed case: a white line on a black frame (a sound effect, a caption bar
// drawn on the artwork) is dialogue as well. The detector runs a second time on
// the inverted page, where such a line is dark ink on a light fill, so the two
// thresholds are what "light ink" and "dark fill" mean on the original page.
constexpr int kTextInkLight = 185; // grey at or above this is a light glyph
constexpr int kTextFillDark = 70; // the darkest a dark balloon fill may be
// A fill is paper or ink, not skin, cloth or a shaded drawing: the three channels
// of a balloon's white agree, and those of skin and most clothing do not. A
// figure's face used to pass as a text block because the fill test only asked how
// light it was, which is what produced the chest-height cut in the han book.
constexpr int kTextFillSpread = 24;

// The largest distance from the paper grey a pixel may sit and still be paper,
// and how far its three channels may spread: a scan's paper moves a few levels,
// and a tinted fill is not paper at all. The paper of a page is the brightest
// coarse grey that covers `kPaperMinShare` of the page and is at least
// `kPaperDarkest`: a page without one (a dark page, a full-page drawing) has no
// paper gutter, and the share stays 0 everywhere.
constexpr int kPaperTolerance = 8;
constexpr int kPaperSpread = 16;
constexpr int kPaperDarkest = 200;
constexpr int kPaperMinShare = 5;

// The largest change of the row mean across one empty band used to be checked
// here, while the page was measured. It is a setting now, and a change of the
// setting must not force a re-measure of the book, so the drift is stored on the
// band and `gapsOf` decides. The old constant is kept for reference:
//     constexpr int kMaxBandSpan = 12;

QImage decodeThumb(const QByteArray &data, QSize *storedSize = nullptr)
{
    if (storedSize != nullptr) {
        *storedSize = QSize();
    }
    if (data.isEmpty()) {
        return QImage();
    }

    QBuffer buffer;
    buffer.setData(data);
    if (!buffer.open(QIODevice::ReadOnly)) {
        return QImage();
    }

    QImageReader reader(&buffer);
    reader.setAutoTransform(false);
    const QSize size = reader.size();
    if (size.isValid() && !size.isEmpty()) {
        const int width = qMin(kThumbWidth, size.width());
        const int height = qMax(1, int(std::lround(qreal(size.height()) * width / size.width())));
        reader.setScaledSize(QSize(width, height));
        QImage image = reader.read();
        if (!image.isNull()) {
            if (storedSize != nullptr) {
                *storedSize = size;
            }
            return image;
        }
    }

    QImage image;
    if (!image.loadFromData(data)) {
        return QImage();
    }
    if (storedSize != nullptr) {
        *storedSize = image.size();
    }
    // The header could not be read: keep the shape by scaling the width only.
    return image.scaledToWidth(qMin(kThumbWidth, image.width()), Qt::SmoothTransformation);
}

// A page decoded at analysis size, plus the stored size it was scaled from. An
// invalid stored size means the bytes could not be read. The image keeps its
// colour: the colour of an empty band is kept for the background window.
QImage decodeAnalysis(const QByteArray &data, QSize *storedSize)
{
    if (data.isEmpty()) {
        return QImage();
    }

    QBuffer buffer;
    buffer.setData(data);
    if (!buffer.open(QIODevice::ReadOnly)) {
        return QImage();
    }

    QImageReader reader(&buffer);
    reader.setAutoTransform(false);
    const QSize size = reader.size();
    if (size.isValid() && !size.isEmpty()) {
        const int width = qMin(kAnalysisWidth, size.width());
        const int height = qMax(1, int(std::lround(qreal(size.height()) * width / size.width())));
        reader.setScaledSize(QSize(width, height));
        const QImage image = reader.read();
        if (!image.isNull()) {
            *storedSize = size;
            return image.convertToFormat(QImage::Format_RGB32);
        }
    }

    QImage image;
    if (!image.loadFromData(data)) {
        *storedSize = QSize();
        return QImage();
    }
    *storedSize = image.size();
    const int width = qMin(kAnalysisWidth, image.width());
    image = image.scaledToWidth(width, Qt::FastTransformation).convertToFormat(QImage::Format_RGB32);
    return image;
}

// The colour an empty band is made of, and whether the rows inside it stay the
// same colour from top to bottom.
struct RunAccumulator {
    int top = 0;
    int bottom = 0;
    qint64 red = 0;
    qint64 green = 0;
    qint64 blue = 0;
    qint64 rows = 0;
    int minMean = 255;
    int maxMean = 0;
    // One byte per `kQuietBandRows` stored rows: the mean grey of the slices that
    // fall in it, so `gapsOf` can find the flat head or tail of a band that drifts
    // as a whole (a break that fades into the drawing below it).
    QVector<qint64> profileSum;
    QVector<int> profileCount;
    // How much of the run is one colour, as the pixels within the row tolerance
    // of their own row mean. It is what says whether the rows may be dropped from
    // a page, not whether a page may end here: a band with no edges at all is a
    // cut point whatever its colour.
    qint64 uniformPixels = 0;
    qint64 measuredPixels = 0;

    void reset(int start)
    {
        top = start;
        bottom = start;
        red = 0;
        green = 0;
        blue = 0;
        rows = 0;
        minMean = 255;
        maxMean = 0;
        profileSum.clear();
        profileCount.clear();
        uniformPixels = 0;
        measuredPixels = 0;
    }

    void add(int stripTop, int stripBottom, qint64 sumRed, qint64 sumGreen, qint64 sumBlue,
             int rowCount, int minRowMean, int maxRowMean, qint64 dominantPixels, qint64 pixels)
    {
        if (rows == 0) {
            top = stripTop;
        }
        bottom = qMax(bottom, stripBottom);
        red += sumRed;
        green += sumGreen;
        blue += sumBlue;
        rows += rowCount;
        minMean = qMin(minMean, minRowMean);
        maxMean = qMax(maxMean, maxRowMean);
        uniformPixels += dominantPixels;
        measuredPixels += pixels;

        // The slice is at most kStripRows tall and steps by half of that, so its
        // middle row places it in the coarse profile. A band of 400 rows gets 25
        // bytes: enough to see where it is flat, small enough to store per band.
        const int bucket = qMax(0, ((stripTop + stripBottom) / 2 - top) / kQuietBandRows);
        if (bucket >= profileSum.size()) {
            profileSum.resize(bucket + 1, 0);
            profileCount.resize(bucket + 1, 0);
        }
        const int sliceMean = rowCount > 0 ? int((sumRed + sumGreen + sumBlue) / (qint64(3) * rowCount)) : 0;
        profileSum[bucket] += sliceMean;
        ++profileCount[bucket];
    }

    EmptyBand band(const QVector<quint8> &white, const QVector<quint8> &black) const
    {
        EmptyBand result;
        result.top = top;
        result.bottom = bottom;
        if (rows > 0) {
            result.red = quint8(red / rows);
            result.green = quint8(green / rows);
            result.blue = quint8(blue / rows);
        }
        result.drift = qMax(0, maxMean - minMean);

        // How much of the band is one neutral tone, as the larger of the two
        // shares: the average is weighted by the rows each coarse slice covers,
        // so a band that starts with paper and ends with ink is measured by
        // what most of it is, not by an average of both.
        const int firstBand = top / kQuietBandRows;
        const int lastBand = qMax(firstBand, (bottom - 1) / kQuietBandRows);
        qint64 whiteSum = 0;
        qint64 blackSum = 0;
        int counted = 0;
        for (int band = firstBand; band <= lastBand; ++band) {
            const int bandTop = band * kQuietBandRows;
            const int from = qMax(top, bandTop);
            const int to = qMin(bottom, bandTop + kQuietBandRows);
            if (to <= from) {
                continue;
            }
            const int weight = to - from;
            whiteSum += qint64(white.value(band)) * weight;
            blackSum += qint64(black.value(band)) * weight;
            counted += weight;
        }
        result.neutral = counted > 0 ? quint8(qMax(int(whiteSum / counted), int(blackSum / counted))) : 0;
        result.uniform = measuredPixels > 0
                ? quint8(qBound(0, int(qRound(100.0 * qreal(uniformPixels) / qreal(measuredPixels))), 100))
                : 100;

        result.profile.reserve(profileSum.size());
        for (int index = 0; index < profileSum.size(); ++index) {
            const int count = profileCount.value(index, 0);
            result.profile.append(quint8(count > 0 ? qBound(0, int(profileSum.at(index) / count), 255) : 0));
        }
        return result;
    }
};

// The lines of type of one page, in stored rows. Dialogue is what the reader
// cannot afford to cut: half a line above a page turn and half below is worse
// than a page that is a little too tall. The detector is deliberately cheap and
// tolerant of misses: it looks at ink components, groups them into lines, and
// grows each line out to the fill that surrounds it. A glyph that is missed
// leaves the page as it was; a region that is found is never cut.
//
// The unit is the *line*, not the glyph. At `kAnalysisWidth` the strokes of
// neighbouring Chinese characters often touch, and half a line of large dialogue
// arrives as one wide ink component; an earlier version threw those away as
// "too big to be a glyph" and missed whole pages of text. A line is accepted
// when it is a row of similar components, or one component wider than it is
// tall, and sits on one flat fill (sampled in a ring around it, not inside it).
//
// Two lists come out: `balloons`, the lines merged into the regions a cut must
// not cross, and `textLines`, one box per line with no frame. The second is the
// count the balloons lose: a rule that asks how many blocks of type one frame
// holds needs the lines, not the merge.
//
// The pass also returns the extent of the fill around each line: the balloon
// frame, which the slicer uses to place a cut just outside the balloon instead
// of through its outline, and the colour of that fill.
//
// The page is the analysis image, so a 800 pixel strip becomes 192 pixels wide.
// Nothing here reads the letters, so no model and no worker is needed.
void measureTextPass(const QImage &image, const QSize &storedSize, bool inverted, QVector<TextRegion> *balloons,
                     QVector<TextRegion> *textLines)
{
    const int width = image.width();
    const int height = image.height();
    const int storedHeight = storedSize.height();
    if (width < 24 || height < 24 || storedHeight <= 0) {
        return;
    }
    // What "ink" and "fill" mean in the values this pass works on. The normal
    // pass reads the page as it is (dark glyphs on a light fill); the inverted
    // pass reads it backwards (light glyphs on a dark fill).
    const int inkMax = inverted ? 255 - kTextInkLight : kTextInk;
    const int fillMin = inverted ? 255 - kTextFillDark : kTextFill;
    const bool lightFill = !inverted;
    balloons->clear();
    textLines->clear();

    const int trim = qMax(1, width / 20);
    const int left = trim;
    const int right = width - trim;
    if (right - left < 8) {
        return;
    }
    const qreal scale = qreal(storedHeight) / height;
    // The same scale across, for the frame's columns. The decoded image keeps the
    // page's aspect, so the two agree; kept apart because the stored width is the
    // header's, not a rounded version of the analysis one.
    const qreal columnScale = qreal(storedSize.width()) / width;
    // A region taller than this is a figure, not a balloon, however tall the page
    // is (see the merge below). One line is held to the same cap, so a line and
    // the balloon it was merged into agree on what was measured.
    const int maxRegionStored = qMin(qMin(int(0.12 * storedHeight), int(1.40 * storedSize.width())), 1200);

    // The grey of every pixel, inverted for the second pass: "ink" is dark here,
    // and the reversed pass looks for light ink on a dark fill.
    QVector<quint8> values(width * height, 0);
    for (int row = 0; row < height; ++row) {
        const QRgb *line = reinterpret_cast<const QRgb *>(image.constScanLine(row));
        for (int column = 0; column < width; ++column) {
            const int grey = qGray(line[column]);
            values[row * width + column] = quint8(inverted ? 255 - grey : grey);
        }
    }

    struct Component {
        int x0 = 0;
        int x1 = 0;
        int y0 = 0;
        int y1 = 0;
        int width() const { return x1 - x0 + 1; }
        int height() const { return y1 - y0 + 1; }
    };
    QVector<Component> components;
    QVector<quint8> visited(width * height, 0);
    QVector<int> stack;
    // A line of Chinese dialogue often comes out of the flood as one wide
    // component: at 192 pixels wide the strokes of neighbouring characters touch,
    // and half a line is one box. The caps here therefore throw away only what
    // cannot be a line of text at all; the line tests below decide the rest. The
    // old per-glyph caps (a twelfth of the width tall, a sixth wide, 400 pixels)
    // are what missed whole pages of large dialogue; see the line rules below.
    const int maxLineHeight = qMax(8, width / 4);
    const int maxComponentArea = 3000;
    for (int row = 0; row < height; ++row) {
        for (int column = left; column < right; ++column) {
            const int start = row * width + column;
            if (visited.at(start) || values.at(start) > inkMax) {
                continue;
            }
            Component box { column, column, row, row };
            int area = 0;
            bool tooLarge = false;
            visited[start] = 1;
            stack.clear();
            stack.append(start);
            while (!stack.isEmpty()) {
                const int at = stack.takeLast();
                const int y = at / width;
                const int x = at % width;
                ++area;
                if (area > maxComponentArea) {
                    tooLarge = true;
                }
                box.x0 = qMin(box.x0, x);
                box.x1 = qMax(box.x1, x);
                box.y0 = qMin(box.y0, y);
                box.y1 = qMax(box.y1, y);
                for (int dy = -1; dy <= 1; ++dy) {
                    for (int dx = -1; dx <= 1; ++dx) {
                        const int nx = x + dx;
                        const int ny = y + dy;
                        if (nx < left || nx >= right || ny < 0 || ny >= height) {
                            continue;
                        }
                        const int next = ny * width + nx;
                        if (visited.at(next) || values.at(next) > inkMax) {
                            continue;
                        }
                        visited[next] = 1;
                        stack.append(next);
                    }
                }
            }
            if (tooLarge || area < 3) {
                continue;
            }
            const int boxWidth = box.x1 - box.x0 + 1;
            const int boxHeight = box.y1 - box.y0 + 1;
            if (boxHeight < 2 || boxHeight > maxLineHeight || boxWidth > right - left) {
                continue;
            }
            if (box.x0 <= trim || box.x1 >= right - 1) {
                continue;
            }
            // A box filled solid is a drawing: letters leave the fill between their
            // strokes. The range is wide, because a merged line is dense.
            const qreal fill = qreal(area) / qreal(boxWidth * boxHeight);
            if (fill < 0.06 || fill > 0.95) {
                continue;
            }
            components.append(box);
        }
    }
    if (components.isEmpty()) {
        return;
    }

    // Group the components into lines: glyphs of one line share their rows and
    // follow each other with a small gap. A single component is a line only when
    // it is a merged one (wide, and close to as tall as its letters), because a
    // lone glyph, a dot or a piece of a drawing is not a line of dialogue.
    struct Box {
        int x0 = 0;
        int x1 = 0;
        int y0 = 0;
        int y1 = 0;
        int width() const { return x1 - x0 + 1; }
        int height() const { return y1 - y0 + 1; }
        bool isEmpty() const { return x1 < x0 || y1 < y0; }
    };
    QVector<Box> lines;
    QVector<bool> used(components.size(), false);
    // Glyphs of one line are close: a Chinese glyph is about 30 stored pixels wide
    // and the gap between two is a third of that, which is a dozen analysis pixels
    // at `kAnalysisWidth`.
    const int maxGap = qMax(3, width / 16);
    for (int index = 0; index < components.size(); ++index) {
        if (used.at(index)) {
            continue;
        }
        used[index] = true;
        const Component &first = components.at(index);
        Box line { first.x0, first.x1, first.y0, first.y1 };
        QVector<int> members;
        members.append(index);
        bool grown = true;
        while (grown) {
            grown = false;
            const int lineHeight = line.height();
            for (int other = 0; other < components.size(); ++other) {
                if (used.at(other)) {
                    continue;
                }
                const Component &candidate = components.at(other);
                const int candidateHeight = candidate.height();
                const int overlap = qMin(line.y1, candidate.y1) - qMax(line.y0, candidate.y0) + 1;
                if (overlap * 2 < qMin(lineHeight, candidateHeight)) {
                    continue;
                }
                const int gap = qMax(candidate.x0 - line.x1 - 1, line.x0 - candidate.x1 - 1);
                if (gap > maxGap) {
                    continue;
                }
                used[other] = true;
                members.append(other);
                grown = true;
                line.x0 = qMin(line.x0, candidate.x0);
                line.x1 = qMax(line.x1, candidate.x1);
                line.y0 = qMin(line.y0, candidate.y0);
                line.y1 = qMax(line.y1, candidate.y1);
            }
        }
        // A fleck of the scan, a piece of the balloon's outline or a punctuation
        // mark is much shorter than the letters beside it. It is dropped from the
        // line instead of throwing the whole line away, which is what used to lose
        // a caption because one two-pixel dot had joined it.
        int tallest = 0;
        for (const int member : std::as_const(members)) {
            tallest = qMax(tallest, components.at(member).height());
        }
        QVector<Box> kept;
        int minHeight = 0;
        int maxHeight = 0;
        for (const int member : std::as_const(members)) {
            const Component &component = components.at(member);
            if (component.height() * 2 < tallest) {
                continue;
            }
            Box box { component.x0, component.x1, component.y0, component.y1 };
            if (kept.isEmpty()) {
                minHeight = box.height();
                maxHeight = box.height();
            } else {
                minHeight = qMin(minHeight, box.height());
                maxHeight = qMax(maxHeight, box.height());
            }
            kept.append(box);
        }
        if (kept.isEmpty()) {
            continue;
        }
        Box keptLine = kept.first();
        for (int at = 1; at < kept.size(); ++at) {
            keptLine.x0 = qMin(keptLine.x0, kept.at(at).x0);
            keptLine.x1 = qMax(keptLine.x1, kept.at(at).x1);
            keptLine.y0 = qMin(keptLine.y0, kept.at(at).y0);
            keptLine.y1 = qMax(keptLine.y1, kept.at(at).y1);
        }
        // A merged line is wider than it is tall, and round enough to be letters: a
        // drawing's ink blob of that shape sitting on one flat fill is rare.
        const bool mergedLine = kept.size() == 1 && keptLine.width() * 10 >= keptLine.height() * 13 &&
                keptLine.height() >= 4;
        // A line of dialogue is several glyphs of the same size. Two blobs are a
        // caption only when they are narrow; three or more of very different
        // heights are pieces of a drawing, not letters.
        const char *why = "ok";
        if (kept.size() < 2 && !mergedLine) {
            why = "single";
        } else if (kept.size() < 3 && keptLine.width() > width / 2) {
            why = "two-wide";
        } else if (!mergedLine && maxHeight > minHeight * 2.2) {
            why = "heights";
        } else if (keptLine.width() < qMax(4, width / 40)) {
            why = "narrow";
        }
        if (qstrcmp(why, "ok") != 0) {
            continue;
        }
        lines.append(keptLine);
    }
    if (lines.isEmpty()) {
        return;
    }

    // The fill each line sits on. It is sampled in a ring around the line, not
    // inside it: a tight box around a dense line of letters is mostly ink and the
    // grey halo a downscaled glyph leaves, which is why the old test threw away
    // whole pages of large dialogue. A line drawn on a shaded or coloured area has
    // no one tone around it and is left alone.
    QVector<Box> regions;
    QVector<Box> frames; // the fill that surrounds the line; empty when not closed
    // The horizontal extent of the fill on each row of its box, from the flood
    // itself. `left`/`right` are absolute analysis columns; `left < 0` is a row
    // with no fill. The flood is the only thing that knows which pixels belong to
    // the balloon: a white balloon on white paper has the page's paper in the same
    // colour, so a test "is this pixel the fill colour" would see the whole page.
    struct RowSpan {
        int left = -1;
        int right = -1;
    };
    QVector<QVector<RowSpan>> fillSpans;
    // The analysis row each span table starts at.
    QVector<int> fillSpanTops;
    // The colour of that fill, per line: the balloon's fill, not the page's paper.
    // Kept beside the boxes so the merge below can carry it into the region.
    QVector<quint32> regionFills;
    // The flood mark of each pixel, reused for every line of the page: the fill of
    // a balloon may be the whole page paper, so the search window is the page and a
    // fresh buffer per line would allocate it again and again.
    QVector<quint32> filledStamp(width * height, 0);
    quint32 floodStamp = 0;
    for (const Box &line : std::as_const(lines)) {
        const int lineHeight = line.height();
        const int pad = qBound(3, lineHeight / 2, 16);
        const int ringTop = qMax(0, line.y0 - pad);
        const int ringBottom = qMin(height, line.y1 + 1 + pad);
        const int ringLeft = qMax(left, line.x0 - pad);
        const int ringRight = qMin(right, line.x1 + 1 + pad);
        const auto insideLine = [&line](int x, int y) {
            return y >= line.y0 && y <= line.y1 && x >= line.x0 && x <= line.x1;
        };
        int total = 0;
        int lightCount = 0;
        // The fill is the tone that recurs, not the mean of every light pixel: the
        // halo of a scaled-down glyph sits between the letters and the paper.
        QVector<int> histogram(256 - fillMin, 0);
        for (int row = ringTop; row < ringBottom; ++row) {
            for (int column = ringLeft; column < ringRight; ++column) {
                if (insideLine(column, row)) {
                    continue;
                }
                const int value = values.at(row * width + column);
                if (value >= fillMin) {
                    ++lightCount;
                    ++histogram[value - fillMin];
                }
                ++total;
            }
        }
        if (total <= 0 || lightCount * 100 < kTextRingFillShare * total) {
            continue;
        }
        int fillBucket = 0;
        for (int bucket = 1; bucket < int(histogram.size()); ++bucket) {
            if (histogram.at(bucket) > histogram.at(fillBucket)) {
                fillBucket = bucket;
            }
        }
        const int fillValue = fillMin + fillBucket;
        int fillCount = 0;
        qint64 fillRed = 0;
        qint64 fillGreen = 0;
        qint64 fillBlue = 0;
        for (int row = ringTop; row < ringBottom; ++row) {
            for (int column = ringLeft; column < ringRight; ++column) {
                if (insideLine(column, row)) {
                    continue;
                }
                const int value = values.at(row * width + column);
                if (value >= fillMin && qAbs(value - fillValue) <= kTextFillTolerance) {
                    ++fillCount;
                    const QRgb pixel = image.pixel(column, row);
                    fillRed += qRed(pixel);
                    fillGreen += qGreen(pixel);
                    fillBlue += qBlue(pixel);
                }
            }
        }
        if (fillCount * 100 < kTextRingFillShare * total) {
            continue;
        }
        // The line has to sit on paper, not on skin or cloth: a balloon fill is
        // one light colour, a lit face is lighter in the red channel and darker in
        // the blue one. This is what keeps a smooth figure from reading as a
        // block of dialogue. The inverted pass asks the same of a dark fill: a
        // black frame is one neutral tone, a dark coat is not.
        const int fillRedMean = int(fillRed / fillCount);
        const int fillGreenMean = int(fillGreen / fillCount);
        const int fillBlueMean = int(fillBlue / fillCount);
        const int fillSpread = qMax(fillRedMean, qMax(fillGreenMean, fillBlueMean)) -
                qMin(fillRedMean, qMin(fillGreenMean, fillBlueMean));
        const int fillGrey = qGray(fillRedMean, fillGreenMean, fillBlueMean);
        if (fillSpread > kTextFillSpread || (lightFill ? fillGrey < 185 : fillGrey > kTextFillDark)) {
            continue;
        }
        // Flood the fill the text sits on. The balloon outline closes the fill, so
        // the flood stops at it: the box that comes out is the frame a cut must
        // clear. The window is the page, because a balloon is often many line
        // heights deep, and the old cap of ten *line* heights is what left most
        // balloons without a frame. A flood that reaches the page border is not a
        // balloon: a caption written straight on the paper, or a fill that escaped
        // through a gap in the outline. The slicer ignores a frame wider than two
        // pages: that one is the white panel the balloons sit on, not a balloon.
        const int limitTop = 0;
        const int limitBottom = height;
        const auto isFill = [&values, width, fillValue, fillMin](int x, int y) {
            const int value = values.at(y * width + x);
            return value >= fillMin && qAbs(value - fillValue) <= kTextFillTolerance;
        };
        QVector<int> seeds;
        for (int row = ringTop; row < ringBottom; ++row) {
            for (int column = ringLeft; column < ringRight; ++column) {
                if (isFill(column, row)) {
                    seeds.append(row * width + column);
                }
            }
        }
        if (seeds.isEmpty()) {
            continue;
        }
        Box region { line.x0, line.x1, line.y0, line.y1 };
        // The flood's extent per row, for the tail. Sized to the analysis image and
        // only read over the box below, so no clearing beyond the fill is needed.
        QVector<int> floodedLeft(height, width);
        QVector<int> floodedRight(height, -1);
        QVector<int> pending;
        ++floodStamp;
        for (const int seed : std::as_const(seeds)) {
            if (filledStamp.at(seed) == floodStamp) {
                continue;
            }
            filledStamp[seed] = floodStamp;
            pending.append(seed);
        }
        while (!pending.isEmpty()) {
            const int at = pending.takeLast();
            const int y = at / width;
            const int x = at % width;
            region.x0 = qMin(region.x0, x);
            region.x1 = qMax(region.x1, x);
            region.y0 = qMin(region.y0, y);
            region.y1 = qMax(region.y1, y);
            floodedLeft[y] = qMin(floodedLeft.at(y), x);
            floodedRight[y] = qMax(floodedRight.at(y), x);
            const int steps[4][2] = { { 1, 0 }, { -1, 0 }, { 0, 1 }, { 0, -1 } };
            for (const auto &step : steps) {
                const int nx = x + step[0];
                const int ny = y + step[1];
                if (nx < 0 || nx >= width || ny < limitTop || ny >= limitBottom) {
                    continue;
                }
                if (!isFill(nx, ny)) {
                    continue;
                }
                const int next = ny * width + nx;
                if (filledStamp.at(next) == floodStamp) {
                    continue;
                }
                filledStamp[next] = floodStamp;
                pending.append(next);
            }
        }
        // Whether the flood left the balloon: a fill that is the page's own paper
        // (the common webtoon case) or that bleeds off the page edge cannot close,
        // and the box it came back with is the page.
        const bool escaped = region.y0 <= limitTop || region.y1 >= limitBottom - 1 ||
                region.x0 <= left || region.x1 >= right - 1;
        // The balloon's own fill is the rows its outline crosses on both sides of
        // the letters. A fill that ran into the page paper, or two balloons that
        // share one white field through a tail, carries rows the outline does not
        // cross; the box is trimmed to the run of rows around the line that still
        // does. This reads the flood's box, so it only works while the flood stayed
        // inside the balloon.
        const int sideGap = qMax(1, width / 80);
        const auto rowHasSides = [&values, width, inkMax, &line, &region, sideGap](int y) {
            const int from = qMax(0, region.x0 - 1);
            const int to = qMin(width - 1, region.x1 + 1);
            for (int x = from; x <= to; ++x) {
                if (x >= line.x0 - sideGap && x <= line.x1 + sideGap) {
                    continue;
                }
                if (values.at(y * width + x) <= inkMax) {
                    return true;
                }
            }
            return false;
        };
        constexpr int kOutlineGap = 3;
        int outlineTop = line.y0;
        int outlineBottom = line.y1;
        if (!escaped) {
            for (int y = line.y0 - 1, quietRows = 0; y >= region.y0; --y) {
                if (rowHasSides(y)) {
                    outlineTop = y;
                    quietRows = 0;
                } else if (++quietRows > kOutlineGap) {
                    break;
                }
            }
            for (int y = line.y1 + 1, quietRows = 0; y <= region.y1; ++y) {
                if (rowHasSides(y)) {
                    outlineBottom = y;
                    quietRows = 0;
                } else if (++quietRows > kOutlineGap) {
                    break;
                }
            }
        }
        // The outline found without the flood: on every row, the nearest ink to the
        // left and to the right of the words. A balloon's fill is bounded by its
        // outline on both sides on every row it spans, so walking out from the words
        // reaches the top and the bottom of the balloon even when its fill is the
        // page's own paper — which is the usual case, and the reason a cut used to
        // land inside a balloon's white. A row with no ink on one side is the page
        // paper, and the walk stops there. The walk is also capped a few text heights
        // from the words: a caption that sits on a panel of artwork would otherwise
        // grow into the panel and turn the whole panel into a wall.
        const int sideSpan = qMax(8, width / 3);
        const int padRows = qMax(6, lineHeight * 3);
        const auto rowBounded = [&values, width, inkMax, &line, sideGap, sideSpan,
                                 &isFill](int y) {
            const int row = y * width;
            bool leftInk = false;
            for (int x = line.x0 - sideGap; x >= qMax(0, line.x0 - sideSpan); --x) {
                if (values.at(row + x) <= inkMax) {
                    leftInk = true;
                    break;
                }
            }
            bool rightInk = false;
            for (int x = line.x1 + sideGap; x <= qMin(width - 1, line.x1 + sideSpan); ++x) {
                if (values.at(row + x) <= inkMax) {
                    rightInk = true;
                    break;
                }
            }
            // A balloon that bleeds off the page has its fill at the page border and
            // its outline only on the other side: the edge of the page closes that
            // side. A caption written on the paper is open on both sides, and a
            // caption beside a drawing is open on one side only and has ink on the
            // other, which is bounded as well — it is a few rows wide and costs a
            // cut little.
            const bool leftOpen = !leftInk && isFill(0, y);
            const bool rightOpen = !rightInk && isFill(width - 1, y);
            return (leftInk || leftOpen) && (rightInk || rightOpen) && (leftInk || rightInk);
        };
        int inkTop = line.y0;
        int inkBottom = line.y1;
        for (int y = line.y0 - 1, quietRows = 0; y >= qMax(0, line.y0 - padRows); --y) {
            if (rowBounded(y)) {
                inkTop = y;
                quietRows = 0;
            } else if (++quietRows > kOutlineGap) {
                break;
            }
        }
        for (int y = line.y1 + 1, quietRows = 0; y < qMin(height, line.y1 + 1 + padRows); ++y) {
            if (rowBounded(y)) {
                inkBottom = y;
                quietRows = 0;
            } else if (++quietRows > kOutlineGap) {
                break;
            }
        }
        const bool hasOutline = inkTop < line.y0 || inkBottom > line.y1;
        // Only the letters are protected by the text region; the frame is what the
        // slicer uses to place a cut just outside the balloon instead of through
        // its outline, and to keep its fill from being read as a page blank.
        const Box lineRegion { qMax(left, line.x0), qMin(right - 1, line.x1), qMax(0, line.y0 - 1),
                               qMin(height - 1, line.y1 + 1) };
        regions.append(lineRegion);
        // The flood's spans over its own box, for the tail: the shape the fill
        // actually has, body and tail together. A flood that reached the edge of
        // the page is the page's own paper, not a balloon (the outline did not
        // close), and its shape says nothing about a tail; a fill that merely
        // extends into the trimmed margin is still a closed balloon.
        const bool openFill = region.x0 <= 0 || region.x1 >= width - 1 || region.y0 <= 0 ||
                region.y1 >= height - 1;
        QVector<RowSpan> spans;
        if (!openFill) {
            spans.reserve(region.y1 - region.y0 + 1);
            for (int row = region.y0; row <= region.y1; ++row) {
                spans.append(floodedLeft.at(row) <= floodedRight.at(row)
                                     ? RowSpan { floodedLeft.at(row), floodedRight.at(row) }
                                     : RowSpan { });
            }
        }
        fillSpans.append(spans);
        fillSpanTops.append(region.y0);
        const quint32 lineFill = quint32(qRgb(fillRedMean, fillGreenMean, fillBlueMean));
        regionFills.append(lineFill);
        // The same line as a box of its own, in stored rows and with no frame. The
        // conversion is the one the merged region gets below, so a line and the
        // balloon it belongs to describe the same rows.
        const int lineTop = qBound(0, int(std::floor(lineRegion.y0 * scale)) - 3, storedHeight);
        const int lineBottom = qBound(lineTop + 1, int(std::ceil((lineRegion.y1 + 1) * scale)) + 3, storedHeight);
        if (lineBottom - lineTop >= 12 && lineBottom - lineTop <= maxRegionStored) {
            TextRegion storedLine;
            storedLine.top = lineTop;
            storedLine.bottom = lineBottom;
            storedLine.fill = lineFill;
            textLines->append(storedLine);
        }
        if (!escaped) {
            // The flood stayed inside: its box is the balloon, trimmed to the rows
            // its outline crosses. The outline found by the scan is a couple of
            // pixels outside it, so the union of the two is the frame.
            frames.append({ qMax(0, region.x0 - 2), qMin(width - 1, region.x1 + 2),
                            qMax(0, qMin(outlineTop, inkTop) - 2),
                            qMin(height - 1, qMax(outlineBottom, inkBottom) + 2) });
        } else if (hasOutline) {
            // The fill is open to the page paper, so the flood proves nothing; the
            // outline the scan found is the balloon's own. Only a few rows were
            // taken above and below the words, which is the padding a balloon keeps
            // around its text, and enough to keep a cut off its last line.
            frames.append({ qMax(0, line.x0 - 2), qMin(width - 1, line.x1 + 2), qMax(0, inkTop - 2),
                            qMin(height - 1, inkBottom + 2) });
        } else {
            frames.append(Box());
        }
    }
    if (regions.isEmpty()) {
        return;
    }

    // Two lines of one balloon are one region: a cut between them would split a
    // sentence in half. The gap between two lines is a few analysis pixels; two
    // balloons above each other are further apart than that. The merged region is
    // capped, so a long column of balloons is still protected line by line
    // instead of turning into a page-high block that forbids every cut.
    const int maxRegionAnalysis = qMax(8, int(maxRegionStored / qMax(1.0, scale)));
    const int lineGap = qMax(2, width / 40);
    QVector<Box> merged;
    QVector<Box> mergedFrames;
    QVector<QVector<RowSpan>> mergedSpans;
    QVector<int> mergedSpanTops;
    QVector<quint32> mergedFills;
    for (int index = 0; index < regions.size(); ++index) {
        const Box &region = regions.at(index);
        const Box &frame = frames.at(index);
        bool mergedInto = false;
        for (int at = 0; at < merged.size(); ++at) {
            Box &existing = merged[at];
            const bool sideBySide = region.x0 <= existing.x1 && region.x1 >= existing.x0;
            const int gap = qMax(region.y0 - existing.y1, existing.y0 - region.y1) - 1;
            const int top = qMin(existing.y0, region.y0);
            const int bottom = qMax(existing.y1, region.y1);
            if (sideBySide && gap <= lineGap && bottom - top + 1 <= maxRegionAnalysis) {
                existing.x0 = qMin(existing.x0, region.x0);
                existing.x1 = qMax(existing.x1, region.x1);
                existing.y0 = top;
                existing.y1 = bottom;
                if (!frame.isEmpty()) {
                    Box &existingFrame = mergedFrames[at];
                    if (existingFrame.isEmpty()) {
                        existingFrame = frame;
                    } else {
                        existingFrame.x0 = qMin(existingFrame.x0, frame.x0);
                        existingFrame.x1 = qMax(existingFrame.x1, frame.x1);
                        existingFrame.y0 = qMin(existingFrame.y0, frame.y0);
                        existingFrame.y1 = qMax(existingFrame.y1, frame.y1);
                    }
                }
                // The fill spans of the lines are one balloon's fill: the union of
                // the two tables, row by row, in absolute analysis rows.
                {
                    const int addTop = fillSpanTops.at(index);
                    const QVector<RowSpan> &add = fillSpans.at(index);
                    const int tableTop = mergedSpanTops.at(at);
                    QVector<RowSpan> &table = mergedSpans[at];
                    const int newTop = qMin(tableTop, addTop);
                    const int newBottom =
                            qMax(tableTop + int(table.size()) - 1, addTop + int(add.size()) - 1);
                    QVector<RowSpan> grown(newBottom - newTop + 1);
                    for (int row = 0; row < table.size(); ++row) {
                        grown[tableTop - newTop + row] = table.at(row);
                    }
                    for (int row = 0; row < add.size(); ++row) {
                        RowSpan &cell = grown[addTop - newTop + row];
                        const RowSpan &other = add.at(row);
                        if (other.left < 0) {
                            continue;
                        }
                        cell.left = cell.left < 0 ? other.left : qMin(cell.left, other.left);
                        cell.right = qMax(cell.right, other.right);
                    }
                    table = grown;
                    mergedSpanTops[at] = newTop;
                }
                // The lines of one balloon sit on one fill; the first one that
                // established a colour is the balloon's.
                if (mergedFills.at(at) == 0) {
                    mergedFills[at] = regionFills.at(index);
                }
                mergedInto = true;
                break;
            }
        }
        if (!mergedInto) {
            merged.append(region);
            mergedFrames.append(frame);
            mergedSpans.append(fillSpans.at(index));
            mergedSpanTops.append(fillSpanTops.at(index));
            mergedFills.append(regionFills.at(index));
        }
    }

    // The tail of one balloon: the side of its fill that comes to a point. The
    // tail is drawn with the balloon's own fill, so the flood reaches through it
    // and the spans it measured are the body and the tail together; there is
    // nothing sticking out of that box to find. What can be read is the shape: how
    // wide the flood is on each row, how tall on each column. A side is the tail
    // when the fill narrows to less than a third of the body's extent over at most
    // a quarter of the box, and no other side narrows anywhere near as much. The
    // second half of the test is what keeps a round balloon from reporting four
    // tails: an ellipse tapers equally at both ends, a tail only at one. A caption
    // bar reads `Unknown`, and so does a balloon whose fill the detector did not
    // establish: the rules that use a tail leave those where they are.
    //
    // The spans are the flood's own pixels, not "pixels of the fill colour": a
    // white balloon on white paper has the page's paper in the same colour, and a
    // colour test would see a body as wide as the page.
    const auto findTail = [width](const QVector<RowSpan> &spans, int top, quint32 fill, int *tailX, int *tailY) {
        *tailX = 0;
        *tailY = 0;
        const int boxHeight = int(spans.size());
        if (fill == 0 || boxHeight < 12) {
            return TailDirection::Unknown;
        }
        int boxLeft = width;
        int boxRight = -1;
        for (const RowSpan &span : spans) {
            if (span.left >= 0) {
                boxLeft = qMin(boxLeft, span.left);
                boxRight = qMax(boxRight, span.right);
            }
        }
        if (boxRight < boxLeft || boxRight - boxLeft + 1 < 12) {
            return TailDirection::Unknown;
        }
        const int boxWidth = boxRight - boxLeft + 1;
        QVector<int> rowWidths(boxHeight, -1);
        QVector<int> columnTop(boxWidth, -1);
        QVector<int> columnBottom(boxWidth, -1);
        QVector<int> widths;
        widths.reserve(boxHeight);
        for (int row = 0; row < boxHeight; ++row) {
            const RowSpan &span = spans.at(row);
            if (span.left < 0) {
                continue;
            }
            rowWidths[row] = span.right - span.left + 1;
            widths.append(rowWidths.at(row));
            for (int column = span.left; column <= span.right; ++column) {
                const int at = column - boxLeft;
                if (columnTop.at(at) < 0) {
                    columnTop[at] = row;
                }
                columnBottom[at] = row;
            }
        }
        QVector<int> heights;
        heights.reserve(boxWidth);
        for (int column = 0; column < boxWidth; ++column) {
            if (columnTop.at(column) >= 0) {
                heights.append(columnBottom.at(column) - columnTop.at(column) + 1);
            }
        }
        if (widths.isEmpty() || heights.isEmpty()) {
            return TailDirection::Unknown;
        }
        // The body's extent is the median of the rows (or columns) that carry
        // fill: a ragged edge, the tail itself and the gaps a glyph leaves do not
        // set it.
        std::sort(widths.begin(), widths.end());
        std::sort(heights.begin(), heights.end());
        const int bodyWidth = widths.at(widths.size() / 2);
        const int bodyHeight = heights.at(heights.size() / 2);
        const int narrowWidth = qMax(2, bodyWidth / 3);
        const int narrowHeight = qMax(2, bodyHeight / 3);

        // How many rows (or columns) of fill at one end of the box are narrower
        // than the body, and where that end is: the first and the last of them.
        const auto verticalNarrowing = [&](bool fromBottom, int *tipRow) {
            int row = fromBottom ? boxHeight - 1 : 0;
            const int step = fromBottom ? -1 : 1;
            while (row >= 0 && row < boxHeight && rowWidths.at(row) < 0) {
                row += step;
            }
            *tipRow = row;
            int depth = 0;
            while (row >= 0 && row < boxHeight && rowWidths.at(row) >= 0 && rowWidths.at(row) < narrowWidth) {
                ++depth;
                row += step;
            }
            return depth;
        };
        const auto horizontalNarrowing = [&](bool fromRight, int *tipColumn) {
            int column = fromRight ? boxWidth - 1 : 0;
            const int step = fromRight ? -1 : 1;
            while (column >= 0 && column < boxWidth && columnTop.at(column) < 0) {
                column += step;
            }
            *tipColumn = column;
            int depth = 0;
            while (column >= 0 && column < boxWidth && columnTop.at(column) >= 0 &&
                   columnBottom.at(column) - columnTop.at(column) + 1 < narrowHeight) {
                ++depth;
                column += step;
            }
            return depth;
        };
        int downTip = -1;
        int upTip = -1;
        int rightTip = -1;
        int leftTip = -1;
        const int down = verticalNarrowing(true, &downTip);
        const int up = verticalNarrowing(false, &upTip);
        const int right = horizontalNarrowing(true, &rightTip);
        const int left = horizontalNarrowing(false, &leftTip);
        int deepest = 0;
        int runnerUp = 0;
        for (const int depth : { down, up, left, right }) {
            if (depth >= deepest) {
                runnerUp = deepest;
                deepest = depth;
            } else if (depth > runnerUp) {
                runnerUp = depth;
            }
        }
        // A tail is local (a quarter of the box at most) and unique (twice the
        // next side). A round end fails the second test; a long taper fails the
        // first and is a drawing's edge, not a tail.
        const int limit = qMax(4, qMax(boxWidth, boxHeight) / 4);
        if (deepest < 3 || deepest > limit || deepest < 2 * runnerUp) {
            return TailDirection::Unknown;
        }
        if (down == deepest) {
            *tailX = (spans.at(downTip).left + spans.at(downTip).right) / 2;
            *tailY = top + downTip;
            return TailDirection::Down;
        }
        if (up == deepest) {
            *tailX = (spans.at(upTip).left + spans.at(upTip).right) / 2;
            *tailY = top + upTip;
            return TailDirection::Up;
        }
        if (right == deepest) {
            *tailX = boxLeft + rightTip;
            *tailY = top + (columnTop.at(rightTip) + columnBottom.at(rightTip)) / 2;
            return TailDirection::Right;
        }
        *tailX = boxLeft + leftTip;
        *tailY = top + (columnTop.at(leftTip) + columnBottom.at(leftTip)) / 2;
        return TailDirection::Left;
    };

    // Stored rows, with a margin, then merged once more: the analysis grid is
    // coarser than the stored page.
    QVector<TextRegion> found;
    for (int index = 0; index < merged.size(); ++index) {
        const Box &region = merged.at(index);
        const int top = qBound(0, int(std::floor(region.y0 * scale)) - 3, storedHeight);
        const int bottom = qBound(top + 1, int(std::ceil((region.y1 + 1) * scale)) + 3, storedHeight);
        if (bottom - top < 12) {
            continue;
        }
        // The cap is geometric, not half the page: a 700-row stretch of a
        // 10000-row page is a figure, not a balloon, however tall the page is.
        if (bottom - top > maxRegionStored) {
            continue;
        }
        TextRegion text;
        text.top = top;
        text.bottom = bottom;
        text.fill = mergedFills.at(index);
        // The tail of the fill, in stored coordinates: the tip of the side that
        // comes to a point. A balloon the measurement cannot read a tail from
        // keeps `Unknown`, and the rules leave it where it is.
        int tailX = 0;
        int tailY = 0;
        text.tailDirection =
                findTail(mergedSpans.at(index), mergedSpanTops.at(index), mergedFills.at(index), &tailX, &tailY);
        if (text.tailDirection != TailDirection::Unknown) {
            text.tailX = qBound(0, int(std::lround(tailX * columnScale)), storedSize.width() - 1);
            text.tailY = qBound(0, int(std::lround(tailY * scale)), storedHeight - 1);
        }
        const Box &frame = mergedFrames.at(index);
        if (!frame.isEmpty()) {
            const int frameTop = qBound(0, int(std::floor(frame.y0 * scale)) - 2, storedHeight);
            const int frameBottom =
                    qBound(frameTop + 1, int(std::ceil((frame.y1 + 1) * scale)) + 2, storedHeight);
            const int frameLeft = qBound(0, int(std::floor(frame.x0 * columnScale)) - 2, storedSize.width());
            const int frameRight =
                    qBound(frameLeft + 1, int(std::ceil((frame.x1 + 1) * columnScale)) + 2, storedSize.width());
            // A frame is not a guard: it is where a cut may not land, and a fill
            // that closed is a balloon. It needs no cap of its own: the flood is
            // trimmed to the rows the balloon's outline crosses, and a fill that
            // leaked reaches the page border and is not a frame at all.
            if (frameBottom - frameTop >= 12 && frameRight - frameLeft >= 12) {
                text.frameTop = frameTop;
                text.frameBottom = frameBottom;
                text.frameLeft = frameLeft;
                text.frameRight = frameRight;
            }
        }
        if (!found.isEmpty() && top <= found.last().bottom) {
            found.last().bottom = qMax(found.last().bottom, bottom);
            if (found.last().fill == 0) {
                found.last().fill = text.fill;
            }
            // One balloon has one tail; the first region that read one keeps it.
            if (!found.last().hasTail() && text.hasTail()) {
                found.last().tailX = text.tailX;
                found.last().tailY = text.tailY;
                found.last().tailDirection = text.tailDirection;
            }
            if (text.frameTop < text.frameBottom) {
                if (found.last().frameTop < found.last().frameBottom) {
                    found.last().frameTop = qMin(found.last().frameTop, text.frameTop);
                    found.last().frameBottom = qMax(found.last().frameBottom, text.frameBottom);
                } else {
                    found.last().frameTop = text.frameTop;
                    found.last().frameBottom = text.frameBottom;
                }
            }
        } else {
            found.append(text);
        }
    }
    // A frame has to contain the letters it belongs to: a line whose fill the flood
    // could not close (open to the page edge, or lost through a gap in the
    // outline) is merged with a line that has a frame, and a cut between the two
    // parts would still shave the balloon if the frame started below the first
    // line. Growing the frame to the text box costs a few rows a cut may not use
    // and keeps the balloon whole, which is the trade this reader makes.
    for (TextRegion &region : found) {
        if (!region.hasFrame()) {
            continue;
        }
        region.frameTop = qMin(region.frameTop, region.top);
        region.frameBottom = qMax(region.frameBottom, region.bottom);
    }
    *balloons = found;
}

// The lines of type of one page, in stored rows. Two passes: dark glyphs on a
// light fill (the common case) and light glyphs on a dark fill (a caption bar or
// a sound effect drawn on black), which is what the text guard needs to know: a
// cut through a white line on a black frame is as wrong as one through black
// letters on paper. The regions of both are merged into one sorted list. The
// lines are sorted the same way but not merged: one line stays one box.
void measureText(const QImage &image, const QSize &storedSize, QVector<TextRegion> *balloons,
                 QVector<TextRegion> *textLines)
{
    QVector<TextRegion> found;
    QVector<TextRegion> lines;
    for (const bool inverted : { false, true }) {
        QVector<TextRegion> pass;
        QVector<TextRegion> passLines;
        measureTextPass(image, storedSize, inverted, &pass, &passLines);
        found += pass;
        lines += passLines;
    }

    const auto byRows = [](const TextRegion &first, const TextRegion &second) {
        return first.top < second.top || (first.top == second.top && first.bottom < second.bottom);
    };
    std::sort(lines.begin(), lines.end(), byRows);
    *textLines = lines;

    if (found.isEmpty()) {
        balloons->clear();
        return;
    }
    std::sort(found.begin(), found.end(), byRows);
    QVector<TextRegion> merged;
    for (const TextRegion &region : std::as_const(found)) {
        if (!merged.isEmpty() && region.top <= merged.last().bottom) {
            merged.last().bottom = qMax(merged.last().bottom, region.bottom);
            if (merged.last().fill == 0) {
                merged.last().fill = region.fill;
            }
            if (region.frameTop < region.frameBottom) {
                if (merged.last().frameTop < merged.last().frameBottom) {
                    merged.last().frameTop = qMin(merged.last().frameTop, region.frameTop);
                    merged.last().frameBottom = qMax(merged.last().frameBottom, region.frameBottom);
                } else {
                    merged.last().frameTop = region.frameTop;
                    merged.last().frameBottom = region.frameBottom;
                }
            }
        } else {
            merged.append(region);
        }
    }
    *balloons = merged;
}

// Empty bands and a quietness profile, both in stored coordinates.
//
// The band is found the way KCC finds a blank strip: take the edges of the
// picture, crop the page border away, and see whether a thin strip carries any
// edge at all. That alone says a page may end there, because there is nothing to
// cut through. How much of the band is one colour is measured as well, and it is
// recorded rather than used as a condition: paper texture, a scan's noise and a
// slow gradient have no edges but are not one value, and they may be cut in yet
// not dropped from the page. `gapsOf` makes that call at slicing time.
// How much the band drifts in brightness from one end to the other is recorded
// the same way: a slow gradient is a drawing, but where the reader draws that
// line is a setting, so `gapsOf` applies it at slicing time.
//
// The quietness profile is the same one the page rule has always used: the least
// average horizontal gradient of each kQuietBandRows rows, which is where a cut
// inside a drawing should land.
//
// The dominant-colour profile is the largest share of one coarse colour in each
// kQuietBandRows slice, in percent. A speech balloon is one fill with a few
// glyphs on it, so a high share; a drawing is shaded or textured, so a low one.
// It is what lets the page rule know a small flat frame is dialogue rather than
// artwork.
//
// The second profile is the share of the two largest coarse colours together.
// A burst drawn as black speed lines around a white balloon is not one fill, so
// the first profile alone does not see it: black and white together cover most
// of the frame, and nothing else does. Storing both lets the reader tell a flat
// drawing from a two-tone dialogue frame without decoding the page again.
//
// The third profile is the share of paper and ink together: pixels whose three
// channels agree and sit near white or near black. It is what a burst that is
// neither one fill nor exactly two coarse colours leaves behind, and what a
// shaded drawing (no neutral pixel at all) or a tinted band (no neutral tone)
// does not. Every page also stores, per empty band, the larger of its two
// neutral shares, so a band that drifts in brightness while staying paper or
// ink can still be told from a gradient.
//
// The fourth profile is the share of the page's own paper: pixels within a few
// levels of the brightest coarse grey that covers a real part of the page. It is
// what finds the gutter between two pictures when a balloon sits in it, which
// the edge measurement cannot do (the balloon's outline is an edge). It is
// deliberately not an empty-band profile: paper only, so a cut taken there still
// cannot cross the letters of the balloon.
void measureContent(const QImage &image, const QSize &storedSize, QVector<EmptyBand> *bands,
                    QVector<quint8> *quiet, QVector<quint8> *dominantProfile,
                    QVector<quint8> *dominantPairProfile, QVector<quint8> *neutralProfile,
                    QVector<TextRegion> *balloons, QVector<TextRegion> *textLines, QVector<quint8> *structure,
                    QVector<quint8> *paperProfile, QVector<quint8> *fillProfile, QVector<quint8> *inkProfile,
                    QVector<quint16> *inkBins, qreal *inkScale, quint32 *pageTone, QVector<quint8> *toneShare,
                    QVector<int> *borderRows, QVector<quint8> *frameInk)
{
    const int width = image.width();
    const int height = image.height();
    const int storedHeight = storedSize.height();
    if (width <= 0 || height <= 0 || storedHeight <= 0) {
        return;
    }

    const qreal scale = qreal(storedHeight) / height;
    const int bandCount = (storedHeight + kQuietBandRows - 1) / kQuietBandRows;
    quiet->fill(255, bandCount);
    dominantProfile->fill(0, bandCount);
    dominantPairProfile->fill(0, bandCount);
    neutralProfile->fill(0, bandCount);
    if (structure != nullptr) {
        structure->fill(0, bandCount * kStructureBins);
    }
    if (paperProfile != nullptr) {
        paperProfile->fill(0, bandCount);
    }
    if (fillProfile != nullptr) {
        fillProfile->fill(0, bandCount);
    }
    if (balloons != nullptr && textLines != nullptr) {
        balloons->clear();
        textLines->clear();
        measureText(image, storedSize, balloons, textLines);
    }
    // The two halves of the neutral profile, one for paper and one for ink. They
    // are kept apart while the page is measured so an empty band can ask which
    // tone it is made of; the profile the slicer reads is their sum.
    QVector<quint8> neutralWhite(bandCount, 0);
    QVector<quint8> neutralBlack(bandCount, 0);

    // The left and right border of a scan is not part of the paper: a grey rim
    // would make every row of the page look like a drawing.
    const int trim = width / 20;
    const int left = qMin(trim, qMax(0, width / 2 - 1));
    const int right = qMax(left + 1, width - trim);

    QVector<qint32> rowMean(height, 0);
    QVector<qint32> rowDominant(height, 0);
    QVector<qint32> rowPixels(height, 0);
    QVector<qint32> rowEdges(height, 0);
    QVector<qint32> rowStrongEdges(height, 0);
    // Which sixteenths of the row carry a strong step. The count above says how
    // much ink a row holds; this says where, so a rule can ask whether the ink is
    // at the sides of a balloon or across its white.
    QVector<quint16> rowStrongBins(height, 0);
    // The same, for a step up or down only: a border that runs across the page is
    // a vertical step at every column, while a vertical line is a horizontal one.
    // The border rows are read from this mask, not from the combined one.
    QVector<quint16> rowVerticalBins(height, 0);
    // How many strong steps each sixteenth holds. One byte is enough (a sixteenth
    // is a dozen columns and a column gives at most one), and it is the count the
    // frame interior needs: a mask can only say that *some* step is inside a
    // balloon's fill, not how much of it is.
    QVector<quint8> rowStrongBinCounts(height * kStructureBins, 0);

    // The coarse brightness of the whole page, 8 levels per bucket: the paper of
    // the page is the brightest grey with a real share of it, and the second pass
    // below measures that grey band by band.
    constexpr int kGreyBuckets = 32;
    QVector<qint64> greyCounts(kGreyBuckets, 0);
    qint64 pagePixels = 0;

    // The histogram is per stored band, not per row: a row that cuts through a
    // balloon is half black and half white, but the band still has one dominant
    // fill. 4 bits per channel is enough to tell a flat fill from shading.
    constexpr int kColorShift = 4;
    constexpr int kColorBuckets = 4096;
    // How far the three channels of a band's dominant colour may disagree and
    // still be one neutral tone. A tinted fill is a drawing's colour, not blank.
    constexpr int kFillSpread = 32;
    QVector<int> colorCounts(kColorBuckets, 0);
    int colorBand = -1;
    int colorPixels = 0;
    int colorBest = 0;
    int colorBestBucket = -1;
    int colorSecond = 0;
    int colorWhite = 0;
    int colorBlack = 0;
    // The page's own tone: the coarse colour with the most pixels of the page.
    // The sum of the pixels that chose it is kept as well, so the stored colour is
    // their mean and not the centre of a 16-level bucket. Glyphs and the fill of a
    // balloon are a minority of a page by construction, which is what keeps them
    // from becoming the tone; there is no palette and no "close to white".
    QVector<qint64> toneCounts(kColorBuckets, 0);
    QVector<qint64> toneSumRed(kColorBuckets, 0);
    QVector<qint64> toneSumGreen(kColorBuckets, 0);
    QVector<qint64> toneSumBlue(kColorBuckets, 0);
    const auto flushColor = [&dominantProfile, &dominantPairProfile, &neutralProfile, &neutralWhite, &neutralBlack,
                             &fillProfile, &colorCounts, &colorBand, &colorPixels, &colorBest, &colorBestBucket,
                             &colorSecond, &colorWhite, &colorBlack]() {
        if (colorBand >= 0 && colorPixels > 0 && colorBand < dominantProfile->size()) {
            (*dominantProfile)[colorBand] = quint8(qBound(0, qRound(100.0 * colorBest / colorPixels), 100));
            (*dominantPairProfile)[colorBand] =
                    quint8(qBound(0, qRound(100.0 * (colorBest + colorSecond) / colorPixels), 100));
            neutralWhite[colorBand] = quint8(qBound(0, qRound(100.0 * colorWhite / colorPixels), 100));
            neutralBlack[colorBand] = quint8(qBound(0, qRound(100.0 * colorBlack / colorPixels), 100));
            (*neutralProfile)[colorBand] = quint8(qBound(
                    0, qRound(100.0 * (colorWhite + colorBlack) / colorPixels), 100));
            // The grey of the band's dominant colour, when that colour is one
            // neutral tone. A page's paper is only the brightest tone of the
            // whole page; the fill of a balloon, a flat white inside a drawing,
            // or the off-white of an export is its own tone, and a band made of
            // it is as blank as the page's margin even though the paper profile
            // does not see it. A tinted colour (a sky, a screen) is not stored:
            // its channels disagree, and only a neutral tone may read as blank.
            if (fillProfile != nullptr && colorBestBucket >= 0) {
                const int red = ((colorBestBucket >> 8) & 15) * 17;
                const int green = ((colorBestBucket >> 4) & 15) * 17;
                const int blue = (colorBestBucket & 15) * 17;
                const int highest = qMax(red, qMax(green, blue));
                const int lowest = qMin(red, qMin(green, blue));
                if (highest - lowest <= kFillSpread) {
                    (*fillProfile)[colorBand] = quint8(qGray(red, green, blue));
                }
            }
        }
        colorCounts.fill(0);
        colorPixels = 0;
        colorBest = 0;
        colorBestBucket = -1;
        colorSecond = 0;
        colorWhite = 0;
        colorBlack = 0;
    };

    for (int row = 0; row < height; ++row) {
        const QRgb *line = reinterpret_cast<const QRgb *>(image.constScanLine(row));
        const int storedRow = qBound(0, int(row * scale), storedHeight - 1);
        const int band = storedRow / kQuietBandRows;
        if (band != colorBand) {
            flushColor();
            colorBand = band;
        }
        qint64 sumRed = 0;
        qint64 sumGreen = 0;
        qint64 sumBlue = 0;
        qint64 gradient = 0;
        int previousGrey = qGray(line[left]);
        for (int column = left; column < right; ++column) {
            const QRgb pixel = line[column];
            const int red = qRed(pixel);
            const int green = qGreen(pixel);
            const int blue = qBlue(pixel);
            sumRed += red;
            sumGreen += green;
            sumBlue += blue;
            const int bucket = ((red >> kColorShift) << 8) | ((green >> kColorShift) << 4) | (blue >> kColorShift);
            const int count = ++colorCounts[bucket];
            ++toneCounts[bucket];
            toneSumRed[bucket] += red;
            toneSumGreen[bucket] += green;
            toneSumBlue[bucket] += blue;
            if (bucket == colorBestBucket) {
                colorBest = count;
            } else if (count > colorBest) {
                colorSecond = colorBest;
                colorBest = count;
                colorBestBucket = bucket;
            } else if (count > colorSecond) {
                colorSecond = count;
            }
            ++colorPixels;
            const int highest = qMax(red, qMax(green, blue));
            const int lowest = qMin(red, qMin(green, blue));
            if (highest - lowest <= kNeutralSpread) {
                if (lowest >= kNeutralWhite) {
                    ++colorWhite;
                } else if (highest <= kNeutralBlack) {
                    ++colorBlack;
                }
            }
            const int grey = qGray(pixel);
            ++greyCounts[grey >> 3];
            ++pagePixels;
            if (column > left) {
                gradient += qAbs(grey - previousGrey);
            }
            previousGrey = grey;
        }
        const int pixels = qMax(1, right - left);
        const int meanRed = int(sumRed / pixels);
        const int meanGreen = int(sumGreen / pixels);
        const int meanBlue = int(sumBlue / pixels);
        rowMean[row] = qGray(meanRed, meanGreen, meanBlue);

        // How much of the row is within tolerance of its own mean colour. The
        // mean moves with a drawing, so a row with a balloon in it never looks
        // uniform, however much of the page is paper.
        int dominantPixels = 0;
        for (int column = left; column < right; ++column) {
            const QRgb pixel = line[column];
            if (qAbs(qRed(pixel) - meanRed) <= kRowTolerance &&
                qAbs(qGreen(pixel) - meanGreen) <= kRowTolerance &&
                qAbs(qBlue(pixel) - meanBlue) <= kRowTolerance) {
                ++dominantPixels;
            }
        }
        rowDominant[row] = dominantPixels;
        rowPixels[row] = pixels;

        const int edge = pixels > 1 ? int(gradient / (pixels - 1)) : 0;
        (*quiet)[band] = qMin((*quiet)[band], quint8(qMin(255, edge)));
    }
    flushColor();

    // The page's own tone, from the histogram the row loop filled. It is stored
    // even for an empty page (white, black or one colour): "most of this page is
    // this colour" is a measurement, and it is what lets a rule ask whether a band
    // is the page's paper instead of whether it is close to white.
    quint32 tone = 0;
    if (pageTone != nullptr && pagePixels > 0) {
        int toneBucket = -1;
        qint64 toneBest = 0;
        for (int bucket = 0; bucket < kColorBuckets; ++bucket) {
            if (toneCounts.at(bucket) > toneBest) {
                toneBest = toneCounts.at(bucket);
                toneBucket = bucket;
            }
        }
        if (toneBucket >= 0 && toneBest > 0) {
            tone = qRgb(int(toneSumRed.at(toneBucket) / toneBest), int(toneSumGreen.at(toneBucket) / toneBest),
                        int(toneSumBlue.at(toneBucket) / toneBest));
        }
        *pageTone = tone;
    }

    // The paper of the page: the brightest coarse grey that covers at least
    // `kPaperMinShare` of it and is light enough to be paper. A page without one
    // (a dark page, a full-page drawing) has no paper gutter, and every band keeps
    // the zero the profile was filled with.
    int paperGrey = -1;
    if (pagePixels > 0) {
        for (int bucket = kGreyBuckets - 1; bucket >= 0; --bucket) {
            const int level = bucket * 8 + 4;
            if (level < kPaperDarkest) {
                break;
            }
            if (greyCounts.at(bucket) * 100 >= qint64(kPaperMinShare) * pagePixels) {
                paperGrey = level;
                break;
            }
        }
    }
    if (toneShare != nullptr) {
        toneShare->fill(0, bandCount);
    }
    // One pass per band answers both questions: how much of it is the page's
    // brightest paper, and how much is the page's own tone. The two are different
    // measurements: the paper of a page is white even when most of the page is a
    // night scene, while the tone says what most of the page is made of.
    const bool wantPaper = paperProfile != nullptr && paperGrey >= 0;
    if (wantPaper || toneShare != nullptr) {
        const int toneRed = qRed(tone);
        const int toneGreen = qGreen(tone);
        const int toneBlue = qBlue(tone);
        for (int band = 0; band < bandCount; ++band) {
            const int storedTop = band * kQuietBandRows;
            const int storedBottom = qMin(storedHeight, storedTop + kQuietBandRows);
            const int rowTop = qBound(0, int(std::floor(storedTop / scale)), height - 1);
            const int rowBottom = qBound(rowTop + 1, int(std::ceil(storedBottom / scale)), height);
            qint64 paperPixels = 0;
            qint64 tonePixels = 0;
            qint64 bandPixels = 0;
            for (int row = rowTop; row < rowBottom; ++row) {
                const QRgb *line = reinterpret_cast<const QRgb *>(image.constScanLine(row));
                for (int column = left; column < right; ++column) {
                    const QRgb pixel = line[column];
                    const int red = qRed(pixel);
                    const int green = qGreen(pixel);
                    const int blue = qBlue(pixel);
                    if (wantPaper && qAbs(qGray(red, green, blue) - paperGrey) <= kPaperTolerance &&
                        qMax(red, qMax(green, blue)) - qMin(red, qMin(green, blue)) <= kPaperSpread) {
                        ++paperPixels;
                    }
                    if (tone != 0 && qAbs(red - toneRed) <= kToneTolerance &&
                        qAbs(green - toneGreen) <= kToneTolerance && qAbs(blue - toneBlue) <= kToneTolerance) {
                        ++tonePixels;
                    }
                    ++bandPixels;
                }
            }
            if (bandPixels > 0) {
                if (wantPaper) {
                    (*paperProfile)[band] = quint8(qBound(0, qRound(100.0 * paperPixels / bandPixels), 100));
                }
                if (toneShare != nullptr) {
                    (*toneShare)[band] = quint8(qBound(0, qRound(100.0 * tonePixels / bandPixels), 100));
                }
            }
        }
    }

    // The 2D edges, one pass over the interior of the page: a line that runs
    // across the page or down it is found either way. The columns are also split
    // into `kStructureBins` slices, and the *horizontal edge energy* of each slice
    // is the signature the slicer compares between neighbouring bands. Energy, not
    // mean grey: a drawing that fades or gets darker keeps its edges, while the
    // boundary between two pictures is where edges appear across the whole width at
    // once. A mean grey instead says "the same tones", which every two pictures of
    // one scene share and no shading keeps.
    const int structureBinWidth = qMax(1, (right - left) / kStructureBins);
    QVector<int> rowBinEdges(height * kStructureBins, 0);
    QVector<int> binPixels(kStructureBins, 0);
    for (int column = left; column < right; ++column) {
        ++binPixels[qMin(kStructureBins - 1, (column - left) / structureBinWidth)];
    }
    for (int row = 0; row < height; ++row) {
        const QRgb *line = reinterpret_cast<const QRgb *>(image.constScanLine(row));
        const QRgb *above = reinterpret_cast<const QRgb *>(image.constScanLine(qMax(0, row - 1)));
        const QRgb *below = reinterpret_cast<const QRgb *>(image.constScanLine(qMin(height - 1, row + 1)));
        int edges = 0;
        int strong = 0;
        int *bins = rowBinEdges.data() + row * kStructureBins;
        for (int column = left + 1; column + 1 < right; ++column) {
            const int centre = qGray(line[column]);
            const int up = qGray(above[column]);
            const int down = qGray(below[column]);
            const int leftPixel = qGray(line[column - 1]);
            const int rightPixel = qGray(line[column + 1]);
            const int laplacian = qAbs(4 * centre - up - down - leftPixel - rightPixel);
            if (laplacian > kEdgeThreshold) {
                ++edges;
            }
            const int vertical = qMax(qAbs(centre - up), qAbs(centre - down));
            const int horizontal = qMax(qAbs(centre - leftPixel), qAbs(centre - rightPixel));
            if (qMax(vertical, horizontal) >= kStrongEdgeStep) {
                ++strong;
                const int bin = qMin(kStructureBins - 1, column * kStructureBins / width);
                rowStrongBins[row] |= quint16(1u << bin);
                if (rowStrongBinCounts.at(row * kStructureBins + bin) < 255) {
                    ++rowStrongBinCounts[row * kStructureBins + bin];
                }
            }
            if (vertical >= kStrongEdgeStep) {
                rowVerticalBins[row] |= quint16(1u << qMin(kStructureBins - 1, column * kStructureBins / width));
            }
            bins[qMin(kStructureBins - 1, (column - left) / structureBinWidth)] += qAbs(centre - rightPixel);
        }
        rowEdges[row] = edges;
        rowStrongEdges[row] = strong;
    }

    // The ink of each analysis row, as the number of its trimmed columns where
    // one pixel step of at least `kStrongEdgeStep` grey levels runs across or
    // down the row (see `State::ink`). A count, not a share: the page is decoded
    // at `kAnalysisWidth`, where the one or two pixels of a hairline are under
    // one percent, and a share threshold that low would also accept the ringing
    // of a JPEG. A stroke gives two counts per crossing, so a blank row is 0 or
    // 1 and any row that a line runs through is higher.
    if (inkProfile != nullptr) {
        inkProfile->resize(height);
        for (int row = 0; row < height; ++row) {
            (*inkProfile)[row] = quint8(qMin(255, int(rowStrongEdges.at(row))));
        }
    }
    if (inkBins != nullptr) {
        *inkBins = rowStrongBins;
    }
    if (inkScale != nullptr) {
        *inkScale = scale;
    }

    // The mean horizontal edge energy of each band's column slices, 0..255. Two
    // bands of one figure carry the same edges in the same places; a step from one
    // picture to the next changes the edges of the whole width at once, which is
    // what tells "the same drawing continues" from "two pictures meet here". A
    // band whose edges all sit at one side (a figure against a flat wall) has its
    // energy in a few bins only, and the comparison is per bin, so it is not
    // mistaken for a band of another shape.
    if (structure != nullptr) {
        for (int band = 0; band < bandCount; ++band) {
            const int storedRow = band * kQuietBandRows;
            const int firstRow = qBound(0, int(std::floor(storedRow / scale)), height - 1);
            const int lastRow = qBound(firstRow + 1, int(std::ceil((storedRow + kQuietBandRows) / scale)), height);
            for (int bin = 0; bin < kStructureBins; ++bin) {
                qint64 sum = 0;
                for (int row = firstRow; row < lastRow; ++row) {
                    sum += rowBinEdges.at(row * kStructureBins + bin);
                }
                const int count = qMax(1, (lastRow - firstRow) * binPixels.at(bin));
                (*structure)[band * kStructureBins + bin] = quint8(qBound(0, int(sum / count), 255));
            }
        }
    }

    // The rows a panel border runs across: a step up or down in nearly every
    // sixteenth of the width. The row has to stand alone to be a border: a run of
    // them is a drawing, or a line of type, and neither is the outline of a panel.
    // A texture of horizontal bands produces such rows at every band edge, so the
    // list is a hint about where a panel outline may be, not a verdict.
    if (borderRows != nullptr) {
        borderRows->clear();
        const int maxRun = qMax(5, height / 60);
        for (int row = 0; row < height;) {
            if (qPopulationCount(quint32(rowVerticalBins.at(row))) < kStructureBins - 3) {
                ++row;
                continue;
            }
            int last = row;
            while (last + 1 < height &&
                   qPopulationCount(quint32(rowVerticalBins.at(last + 1))) >= kStructureBins - 3) {
                ++last;
            }
            if (last - row + 1 <= maxRun) {
                const int middle = (row + last) / 2;
                borderRows->append(qBound(0, int(std::lround(middle * scale)), storedHeight - 1));
            }
            row = last + 1;
        }
    }

    // How much ink lies inside a balloon's fill on each analysis row. The row ink
    // counts the balloon's own outline exactly like a stroke across its white, so
    // it cannot say whether a row inside a frame is padding or a line drawn
    // through it; this counts only the steps strictly inside the frame's interior
    // columns. A rule that has to end a page between two blocks of one frame asks
    // this, not the row ink. The interior is the sixteenths that lie wholly inside
    // the frame and a margin inside its outline: a balloon narrower than about
    // four sixteenths of the page has no such slice and reads 0.
    if (frameInk != nullptr) {
        frameInk->fill(0, height);
        if (balloons != nullptr && !balloons->isEmpty()) {
            const qreal columnScale = qreal(qMax(1, storedSize.width())) / width;
            const int margin = qMax(2, width / 64);
            for (const TextRegion &region : std::as_const(*balloons)) {
                if (!region.hasFrame() || region.frameLeft >= region.frameRight) {
                    continue;
                }
                const int interiorLeft = int(std::floor(region.frameLeft / columnScale)) + margin;
                const int interiorRight = int(std::ceil(region.frameRight / columnScale)) - margin;
                if (interiorRight <= interiorLeft) {
                    continue;
                }
                const int firstRow = qBound(0, int(std::floor(region.frameTop / scale)), height - 1);
                const int lastRow = qBound(firstRow + 1, int(std::ceil(region.frameBottom / scale)), height);
                for (int row = firstRow; row < lastRow; ++row) {
                    int count = 0;
                    for (int bin = 0; bin < kStructureBins; ++bin) {
                        const int binLeft = bin * width / kStructureBins;
                        const int binRight = (bin + 1) * width / kStructureBins;
                        if (binLeft < interiorLeft || binRight > interiorRight) {
                            continue;
                        }
                        count += rowStrongBinCounts.at(row * kStructureBins + bin);
                    }
                    (*frameInk)[row] = quint8(qMin(255, int((*frameInk).at(row)) + count));
                }
            }
        }
    }

    RunAccumulator run;
    bool open = false;
    bool runUniform = false;
    for (int stored = 0; stored < storedHeight; stored += kStripStep) {
        const int stripTop = stored;
        const int stripBottom = qMin(storedHeight, stored + kStripRows);
        const int rowTop = qBound(0, int(std::floor(stripTop / scale)), height - 1);
        const int rowBottom = qBound(rowTop + 1, int(std::ceil(stripBottom / scale)), height);

        qint64 edges = 0;
        qint64 dominant = 0;
        qint64 pixels = 0;
        qint64 sumRed = 0;
        qint64 sumGreen = 0;
        qint64 sumBlue = 0;
        int minMean = 255;
        int maxMean = 0;
        for (int row = rowTop; row < rowBottom; ++row) {
            edges += rowEdges.at(row);
            dominant += rowDominant.at(row);
            pixels += rowPixels.at(row);
            const QRgb *line = reinterpret_cast<const QRgb *>(image.constScanLine(row));
            qint64 rowRed = 0;
            qint64 rowGreen = 0;
            qint64 rowBlue = 0;
            for (int column = left; column < right; ++column) {
                const QRgb pixel = line[column];
                rowRed += qRed(pixel);
                rowGreen += qGreen(pixel);
                rowBlue += qBlue(pixel);
            }
            // The colour of a band is the average of the row averages: the
            // accumulator counts rows, not pixels.
            const int columns = qMax(1, right - left);
            sumRed += rowRed / columns;
            sumGreen += rowGreen / columns;
            sumBlue += rowBlue / columns;
            minMean = qMin(minMean, int(rowMean.at(row)));
            maxMean = qMax(maxMean, int(rowMean.at(row)));
        }

        const int sampleRows = qMax(1, rowBottom - rowTop);
        const bool edgeFree = pixels > 0 && qreal(edges) <= kMaxEdgeShare * qreal(pixels);
        const bool uniform = pixels > 0 && qreal(dominant) >= kUniformRowShare * qreal(pixels);

        // A band is one stretch with no edges at all, and it is split where it
        // stops being one colour. The two are measured apart because they answer
        // different questions: a strip with no edge is a place where a page may
        // end, and only a strip that is also one colour is a place whose rows may
        // be dropped. Paper texture and a slow gradient fail the second and pass
        // the first, which is exactly the case of a white area that carries no
        // drawing yet is not one value across.
        if (edgeFree && open && uniform != runUniform) {
            if (run.bottom - run.top >= kMinBackgroundRows) {
                bands->append(run.band(neutralWhite, neutralBlack));
            }
            open = false;
        }
        if (edgeFree) {
            if (!open) {
                run.reset(stripTop);
                open = true;
                runUniform = uniform;
            }
            run.add(stripTop, stripBottom, sumRed, sumGreen, sumBlue, sampleRows, minMean, maxMean, dominant, pixels);
        } else if (open) {
            if (run.bottom - run.top >= kMinBackgroundRows) {
                bands->append(run.band(neutralWhite, neutralBlack));
            }
            // The old test, kept for reference: the band was dropped here when it
            // drifted in brightness.
            // if (run.bottom - run.top >= kMinBackgroundRows && run.maxMean - run.minMean <= kMaxBandSpan) {
            //     bands->append(run.band());
            // }
            open = false;
        }
    }
    if (open && run.bottom - run.top >= kMinBackgroundRows) {
        bands->append(run.band(neutralWhite, neutralBlack));
    }

    // The signature of the bands touching each blank. The blank's own signature
    // says nothing (its rows carry no edges by definition); the question a rule
    // asks is whether the drawings on its two sides continue each other, and that
    // is the band above and the band below.
    if (structure != nullptr && bands != nullptr) {
        for (EmptyBand &band : *bands) {
            // The nearest band that lies entirely on its own side: a band that
            // straddles the blank's edge already carries blank rows, and its
            // average says less about the drawing than the one just before it.
            int above = -1;
            if (band.top > 0) {
                above = (band.top - 1) / kQuietBandRows;
                if (above * kQuietBandRows + kQuietBandRows > band.top && above > 0) {
                    --above;
                }
            }
            int below = -1;
            if (band.bottom < storedHeight) {
                below = band.bottom / kQuietBandRows;
                if (below * kQuietBandRows < band.bottom) {
                    ++below;
                }
            }
            if (above >= 0 && above < bandCount) {
                band.aboveStructure = structure->mid(above * kStructureBins, kStructureBins);
            }
            if (below >= 0 && below < bandCount) {
                band.belowStructure = structure->mid(below * kStructureBins, kStructureBins);
            }
        }
    }
}

} // namespace

PageMeasurement measureAnalysisImage(const QImage &image, const QSize &storedSize)
{
    PageMeasurement measurement;
    measurement.storedSize = storedSize;
    if (image.isNull() || !storedSize.isValid() || storedSize.isEmpty()) {
        measurement.storedSize = QSize();
        return measurement;
    }
    // The profiles read the pixels as RGB32; a cached thumbnail may have come
    // from the seam, which keeps whatever the reader produced.
    const QImage rgb = image.format() == QImage::Format_RGB32 ? image : image.convertToFormat(QImage::Format_RGB32);
    measureContent(rgb, storedSize, &measurement.bands, &measurement.quiet, &measurement.dominant,
                   &measurement.dominantPair, &measurement.neutral, &measurement.balloons, &measurement.textLines,
                   &measurement.structure, &measurement.paper, &measurement.fill, &measurement.ink,
                   &measurement.inkBins, &measurement.inkScale, &measurement.tone, &measurement.toneShare,
                   &measurement.borderRows, &measurement.frameInk);
    return measurement;
}

PageMeasurement measurePage(const QByteArray &data)
{
    PageMeasurement measurement;
    const QImage image = decodeAnalysis(data, &measurement.storedSize);
    if (image.isNull() || !measurement.storedSize.isValid() || measurement.storedSize.isEmpty()) {
        measurement.storedSize = QSize();
        return measurement;
    }
    return measureAnalysisImage(image, measurement.storedSize);
}

QSize pageSizeOf(const QByteArray &data)
{
    if (data.isEmpty()) {
        return QSize();
    }

    QBuffer buffer;
    buffer.setData(data);
    if (!buffer.open(QIODevice::ReadOnly)) {
        return QSize();
    }

    QImageReader reader(&buffer);
    reader.setAutoTransform(false);
    const QSize size = reader.size();
    if (size.isValid() && !size.isEmpty()) {
        return size;
    }

    QImage image;
    if (!image.loadFromData(data)) {
        return QSize();
    }
    return image.size();
}

class Scanner::PageJob : public QRunnable
{
public:
    PageJob(Scanner *scanner, int tier, quint64 generation, int pageIndex, QByteArray data)
        : scanner(scanner), tier(tier), generation(generation), pageIndex(pageIndex), data(std::move(data))
    {
    }

    void run() override
    {
        if (scanner->generations[tier].load() != generation) {
            return;
        }

        // The seam of this page may have decoded it already; the analysis image is
        // the same at both entry points, so the second decode is skipped.
        PageMeasurement measurement;
        Scanner::Thumb cached;
        if (scanner->takeThumb(pageIndex, &cached)) {
            measurement = measureAnalysisImage(cached.image, cached.storedSize);
        } else {
            const QImage image = decodeAnalysis(data, &measurement.storedSize);
            if (image.isNull() || !measurement.storedSize.isValid() || measurement.storedSize.isEmpty()) {
                measurement.storedSize = QSize();
            } else {
                measurement = measureAnalysisImage(image, measurement.storedSize);
                if (measurement.isMeasured()) {
                    scanner->keepThumb(pageIndex, Scanner::Thumb { image, measurement.storedSize });
                }
            }
        }

        Scanner *const target = scanner;
        const int scanTier = tier;
        const quint64 scanGeneration = generation;
        const int measuredPage = pageIndex;
        QMetaObject::invokeMethod(
                target,
                [target, scanTier, scanGeneration, measuredPage, measurement] {
                    if (target->generations[scanTier].load() != scanGeneration) {
                        return;
                    }
                    emit target->pageMeasured(measuredPage, measurement);
                },
                Qt::QueuedConnection);
    }

private:
    Scanner *scanner;
    int tier;
    quint64 generation;
    int pageIndex;
    QByteArray data;
};

class Scanner::PairJob : public QRunnable
{
public:
    PairJob(Scanner *scanner, int tier, quint64 generation, int pairIndex, QByteArray previousData,
            QByteArray nextData)
        : scanner(scanner), tier(tier), generation(generation), pairIndex(pairIndex), previousData(std::move(previousData)), nextData(std::move(nextData))
    {
    }

    void run() override
    {
        if (scanner->generations[tier].load() != generation) {
            return;
        }

        // The pair's two pages are decoded once for the whole sweep: the content
        // measurement has usually just produced one or both of them.
        Scanner::Thumb cached;
        QImage previous;
        QImage next;
        if (scanner->takeThumb(pairIndex, &cached)) {
            previous = cached.image;
        } else {
            QSize stored;
            previous = decodeThumb(previousData, &stored);
            if (!previous.isNull()) {
                scanner->keepThumb(pairIndex, Scanner::Thumb { previous, stored });
            }
        }
        if (scanner->takeThumb(pairIndex + 1, &cached)) {
            next = cached.image;
        } else {
            QSize stored;
            next = decodeThumb(nextData, &stored);
            if (!next.isNull()) {
                scanner->keepThumb(pairIndex + 1, Scanner::Thumb { next, stored });
            }
        }
        const int seam = int(seamState(previous, next));

        Scanner *const target = scanner;
        const int scanTier = tier;
        const quint64 scanGeneration = generation;
        const int measuredPair = pairIndex;
        QMetaObject::invokeMethod(
                target,
                [target, scanTier, scanGeneration, measuredPair, seam] {
                    if (target->generations[scanTier].load() != scanGeneration) {
                        return;
                    }
                    emit target->pairMeasured(measuredPair, seam);
                },
                Qt::QueuedConnection);
    }

private:
    Scanner *scanner;
    int tier;
    quint64 generation;
    int pairIndex;
    QByteArray previousData;
    QByteArray nextData;
};

bool Scanner::takeThumb(int page, Thumb *thumb) const
{
    if (thumb == nullptr) {
        return false;
    }
    QMutexLocker locker(&thumbMutex);
    const auto found = thumbs.constFind(page);
    if (found == thumbs.constEnd()) {
        return false;
    }
    *thumb = found.value();
    return true;
}

void Scanner::keepThumb(int page, const Thumb &thumb)
{
    if (page < 0 || thumb.image.isNull()) {
        return;
    }
    QMutexLocker locker(&thumbMutex);
    thumbs.insert(page, thumb);
    thumbOrder.removeAll(page);
    thumbOrder.append(page);
    while (thumbOrder.size() > kThumbCache) {
        thumbs.remove(thumbOrder.takeFirst());
    }
}

void Scanner::clearThumbs()
{
    QMutexLocker locker(&thumbMutex);
    thumbs.clear();
    thumbOrder.clear();
}

Scanner::Scanner(QObject *parent)
    : QObject(parent)
{
    // Three tiers: the page on screen at normal priority, the pre-scan ahead of
    // the reader below normal, and the rest of the book at low priority. The
    // pools of the first two tiers have one thread, so a long sweep page cannot
    // delay the page the reader is looking at.
    //
    // The sweep is the whole book, and one worker made it the slowest part of
    // opening a long strip: a 460-page book took about seven minutes to fill in
    // its exact cuts. Its pages are independent, so it runs on a few workers;
    // they are still the lowest priority, and a page on screen keeps its own
    // worker and its normal priority.
    const int sweepThreads = qBound(2, QThread::idealThreadCount() / 2, 3);
    for (int tier = 0; tier < kTiers; ++tier) {
        pools[tier].setMaxThreadCount(tier == 2 ? sweepThreads : 1);
        pools[tier].setThreadPriority(tier == 0 ? QThread::NormalPriority
                                                : (tier == 1 ? QThread::LowPriority : QThread::LowestPriority));
    }
}

Scanner::~Scanner()
{
    for (int tier = 0; tier < kTiers; ++tier) {
        generations[tier].fetch_add(1);
        pools[tier].waitForDone();
    }
    clearThumbs();
}

void Scanner::reset()
{
    for (int tier = 0; tier < kTiers; ++tier) {
        generations[tier].fetch_add(1);
    }
    clearThumbs();
}

void Scanner::invalidate(ScanPriority priority)
{
    generations[tierOf(priority)].fetch_add(1);
}

void Scanner::enqueuePage(int pageIndex, const QByteArray &data, ScanPriority priority)
{
    if (data.isEmpty() || pageIndex < 0) {
        return;
    }
    const int tier = tierOf(priority);
    pools[tier].start(new PageJob(this, tier, generations[tier].load(), pageIndex, data));
}

void Scanner::enqueuePair(int pairIndex, const QByteArray &previousData, const QByteArray &nextData,
                          ScanPriority priority)
{
    if (previousData.isEmpty() || nextData.isEmpty()) {
        return;
    }
    const int tier = tierOf(priority);
    pools[tier].start(new PairJob(this, tier, generations[tier].load(), pairIndex, previousData, nextData));
}

} // namespace Webtoon

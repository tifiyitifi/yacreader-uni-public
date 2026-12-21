#ifndef WEBTOON_SCANNER_H
#define WEBTOON_SCANNER_H

#include "webtoon_background.h"
#include "webtoon_slicer.h"

#include <QByteArray>
#include <QHash>
#include <QImage>
#include <QList>
#include <QMutex>
#include <QObject>
#include <QSize>
#include <QThreadPool>

#include <atomic>

namespace Webtoon {

// Page size from the header, without decoding the pixels. Returns an invalid
// size when the bytes cannot be read.
QSize pageSizeOf(const QByteArray &data);

// What one decoded page measured, in the stored coordinates of that page. It is
// returned by `measurePage` and carried by `Scanner::pageMeasured`, so a field
// added to the measurement is one member instead of one more out-parameter at
// every call site.
struct PageMeasurement {
    // Invalid when the page could not be decoded; the profiles are empty then.
    QSize storedSize;
    QVector<EmptyBand> bands;
    QVector<quint8> quiet;
    QVector<quint8> dominant;
    QVector<quint8> dominantPair;
    QVector<quint8> neutral;
    QVector<TextRegion> balloons;
    // Each line of type the balloons were merged from, in stored rows and with no
    // frame: one box per line, so a rule can count the blocks inside one balloon.
    QVector<TextRegion> textLines;
    QVector<quint8> structure;
    QVector<quint8> paper;
    QVector<quint8> fill;
    QVector<quint8> ink;
    // Where that ink is: one 16-bit mask per analysis row, bit b set when a
    // strong step sits in the b-th sixteenth of the row, counted from the left
    // edge of the page. `ink` says how much a row carries; this says whether it
    // lies across the width or only at the sides, which is what tells a balloon's
    // own outline from a stroke that crosses its white.
    QVector<quint16> inkBins;
    qreal inkScale = 0.0;
    // The page's own tone as `qRgb`: the coarse colour most of the page is made
    // of, glyphs and balloon fills being a minority of its pixels. 0 when the page
    // was not measured; a black page is `qRgb(0, 0, 0)`, which is not 0.
    quint32 tone = 0;
    // The share of each `kQuietBandRows` slice within `kToneTolerance` of `tone`,
    // in percent: 100 is a slice of the page's own paper, a drawing is lower.
    QVector<quint8> toneShare;
    // The stored rows that carry a thin, full-width border: a row where a strong
    // step sits in nearly every slice of the width, and no such row next to it. A
    // panel outline, not a drawing. A run of adjacent rows is kept as its middle
    // row, in stored coordinates.
    QVector<int> borderRows;
    // How much ink lies inside the fill of a balloon on each analysis row: the
    // strong steps strictly within a frame's interior columns, counted (0..255).
    // 0 on rows that cross no frame. Same row grid as `ink`, same `inkScale`.
    QVector<quint8> frameInk;

    bool isMeasured() const { return storedSize.isValid() && !storedSize.isEmpty(); }
};

// Measures one encoded page the way the reader does: decodes it at analysis size
// and returns the empty bands (with the signature of the bands beside each one),
// the profiles, the balloons (with the columns of their fill and their tail), the
// edge structure, the paper, the fill of the page, the ink of each analysis row
// (with the stored-rows-per-row scale that places it on the page), the rows a
// panel border crosses, the ink that lies inside a balloon's fill, and the page's
// own tone. Public so a test (or a diagnostic tool) runs exactly the same code;
// the reader calls it from its scan worker. A page that cannot be decoded comes
// back with an invalid `storedSize` and empty vectors.
PageMeasurement measurePage(const QByteArray &data);

// Which worker measures a job. `Foreground` is the page on screen and the seams
// beside it: its own worker at normal priority, so it never waits behind the
// rest of the book. `Prescan` is the window ahead of the reader: its own worker,
// and the window can be thrown away when the reader jumps. `Sweep` is the rest of
// the book, the measurement that fills in the page numbers: one low-priority
// worker that a jump never interrupts.
enum class ScanPriority {
    Foreground = 0,
    Prescan = 1,
    Sweep = 2
};

// Measures a webtoon off the GUI thread: which bands of a page carry no
// artwork, how quiet each strip of rows is, and whether the bottom of one page
// continues into the top of the next.
//
// The empty bands are measured from the edges, not from a palette: a band is a
// run of rows whose pixels are nearly one colour from the left edge to the right
// one and whose rows hardly change from one to the next. A black scene break on
// white paper and a white gutter on black paper are both found.
//
// Three workers: one at normal priority for what is on screen, one at
// below-normal priority for the window ahead of the reader, and one at low
// priority for the rest of the book, so the reader never waits for a measurement
// it did not ask for.
class Scanner : public QObject
{
    Q_OBJECT
public:
    explicit Scanner(QObject *parent = nullptr);
    ~Scanner() override;

    // Drops every job of both workers that has not started yet.
    void reset();
    // Drops the jobs of one worker that have not started yet and makes the ones
    // already running drop their result. Used when the reader jumps: the pages
    // the previous position was measured for are not the ones it is about to
    // read.
    void invalidate(ScanPriority priority);
    // Content of one page, decoded at analysis size: the empty bands, the
    // quietness profile, the dominant-colour profile, the share of the two
    // largest colours, the share of paper and ink together and the page's own
    // tone, all in the stored coordinates of the page. `pageMeasured` is emitted
    // with an invalid size when the page cannot be decoded, so the sweep can move
    // on.
    void enqueuePage(int pageIndex, const QByteArray &data,
                     ScanPriority priority = ScanPriority::Sweep);
    // The seam between two consecutive pages. Only used to tell a webtoon from a
    // page manga while the kind of the book is still undecided.
    void enqueuePair(int pairIndex, const QByteArray &previousData, const QByteArray &nextData,
                     ScanPriority priority = ScanPriority::Sweep);

signals:
    void pageMeasured(int pageIndex, const Webtoon::PageMeasurement &measurement);
    // `seam` is a Webtoon::Seam: -1 unknown, 0 break, 1 continue, 2 blank side.
    void pairMeasured(int pairIndex, int seam);

private:
    class PairJob;
    class PageJob;

    static constexpr int kTiers = 3;
    static int tierOf(ScanPriority priority)
    {
        return priority == ScanPriority::Foreground ? 0 : (priority == ScanPriority::Prescan ? 1 : 2);
    }

    // What a page costs to decode is the expensive half of the sweep, and the
    // content measurement and the seam of the same page decode it once each. One
    // small LRU of the analysis image, shared by both, removes the second decode:
    // the two sweeps walk the book in the same order, so the seam of a pair finds
    // both of its pages there. It is the only state the workers share, so it has
    // its own mutex and keeps a copy of the image (QImage shares the pixels).
    struct Thumb {
        QImage image;
        QSize storedSize;
    };
    bool takeThumb(int page, Thumb *thumb) const;
    void keepThumb(int page, const Thumb &thumb);
    void clearThumbs();

    QThreadPool pools[kTiers];
    std::atomic<quint64> generations[kTiers] = { };
    mutable QMutex thumbMutex;
    QHash<int, Thumb> thumbs;
    QList<int> thumbOrder;
    static constexpr int kThumbCache = 16;

    friend class PairJob;
    friend class PageJob;
};

} // namespace Webtoon

Q_DECLARE_METATYPE(Webtoon::PageMeasurement)

#endif // WEBTOON_SCANNER_H

#include "spread_scanner.h"

#include <QBuffer>
#include <QImageReader>
#include <QMetaObject>
#include <QRunnable>
#include <QThread>

#include <cmath>
#include <utility>

namespace {
// The overlap search needs the page at a real resolution: a spread shares about
// 4.5% of its width, which is 33 columns at 1024 and only 17 at 512, and the
// rounding error of 512 is enough to miss a true spread. Only one page of each
// pair is kept in memory at a time.
constexpr int kScanHeight = 1024;

QImage decodeDownscaled(const QByteArray &data, QSize &storedSize)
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
    storedSize = reader.size();
    if (storedSize.isValid() && !storedSize.isEmpty()) {
        if (storedSize.height() > kScanHeight) {
            const int width = qMax(1, static_cast<int>(std::lround(storedSize.width() * double(kScanHeight) / storedSize.height())));
            reader.setScaledSize(QSize(width, kScanHeight));
        }
        const QImage image = reader.read();
        if (!image.isNull()) {
            return image;
        }
    }

    // Some backends do not answer size() or ignore setScaledSize. Read the page
    // whole and scale it here: slower, but only for those pages.
    QImage image;
    if (!image.loadFromData(data)) {
        storedSize = QSize();
        return QImage();
    }
    storedSize = image.size();
    if (image.height() > kScanHeight) {
        image = image.scaledToHeight(kScanHeight, Qt::SmoothTransformation);
    }
    return image;
}

// The stored size of a page, from its header. An invalid size means the backend
// could not answer, and the caller has to decode to learn the shape.
QSize storedSizeOf(const QByteArray &data)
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
    return reader.size();
}
} // namespace

class SpreadScanner::ScanJob : public QRunnable
{
public:
    ScanJob(SpreadScanner *scanner, quint64 generation, int page, QByteArray pageData, QByteArray previousData,
            const SpreadJoin::DetectorParams &params)
        : scanner(scanner), generation(generation), page(page), pageData(std::move(pageData)), previousData(std::move(previousData)), params(params)
    {
    }

    void run() override
    {
        if (scanner->generation.load() != generation) {
            return;
        }

        const QSize storedSize = storedSizeOf(pageData);
        if (!SpreadJoin::couldBeSpreadHalf(storedSize, params)) {
            // spread-join: a header is enough to reject a page that can never be
            // half of a spread. On a webtoon this is every page, and decoding
            // them was what kept the scan running for minutes.
            SpreadJoin::PageShape shape;
            shape.width = storedSize.width();
            shape.height = storedSize.height();
            shape.known = true;

            // The next job must not decode this page as its previous page. A
            // cached page number with a null image says exactly that.
            scanner->cachedImage = QImage();
            scanner->cachedSize = storedSize;
            scanner->cachedPage = page;
            scanner->cachedGeneration = generation;

            // It also cannot be joined with the page before it: the pair has no
            // left half. Reporting it keeps the grouping from waiting.
            publish(page, shape, page > 0, SpreadJoin::SpreadAnalysis());
            return;
        }

        QSize pageSize;
        const QImage pageImage = decodeDownscaled(pageData, pageSize);
        if (pageImage.isNull()) {
            // A page the decoder cannot read is still a page: the scan is the prefix the
            // grouping waits for, so answering nothing here would stop every page after it.
            // Report it with an unknown shape and no pair, and leave the cache saying that
            // this page has no image, so the next job does not reuse an older one.
            scanner->cachedImage = QImage();
            scanner->cachedSize = storedSize;
            scanner->cachedPage = page;
            scanner->cachedGeneration = generation;

            SpreadJoin::PageShape unknown;
            unknown.width = storedSize.width();
            unknown.height = storedSize.height();
            unknown.known = false;
            publish(page, unknown, page > 0, SpreadJoin::SpreadAnalysis());
            return;
        }

        SpreadJoin::PageShape shape;
        shape.width = pageSize.width();
        shape.height = pageSize.height();
        shape.known = true;

        SpreadJoin::SpreadAnalysis analysis;
        const bool hasPair = page > 0;
        if (hasPair) {
            QSize previousSize;
            QImage previousImage;
            if (scanner->cachedGeneration == generation && scanner->cachedPage == page - 1) {
                previousImage = scanner->cachedImage;
                previousSize = scanner->cachedSize;
            } else if (!previousData.isEmpty()) {
                const QSize previousStored = storedSizeOf(previousData);
                if (SpreadJoin::couldBeSpreadHalf(previousStored, params)) {
                    previousImage = decodeDownscaled(previousData, previousSize);
                } else {
                    previousSize = previousStored;
                }
            }
            if (!previousImage.isNull() && SpreadJoin::couldBeSpreadHalf(previousSize, params)) {
                analysis = SpreadJoin::analyzeHorizontalSeam(previousImage, pageImage, previousSize, pageSize, params);
            }
        }

        // The next job needs this page as its previous page.
        scanner->cachedImage = pageImage;
        scanner->cachedSize = pageSize;
        scanner->cachedPage = page;
        scanner->cachedGeneration = generation;

        publish(page, shape, hasPair, analysis);
    }

private:
    // The result is delivered on the scanner's thread, and dropped if the scan
    // was reset in the meantime.
    void publish(int scannedPage, const SpreadJoin::PageShape &shape, bool hasPair,
                 const SpreadJoin::SpreadAnalysis &analysis)
    {
        SpreadScanner *const target = scanner;
        const quint64 scanGeneration = generation;
        QMetaObject::invokeMethod(
                target,
                [target, scanGeneration, scannedPage, shape, hasPair, analysis] {
                    if (target->generation.load() != scanGeneration) {
                        return;
                    }
                    emit target->pageScanned(scannedPage, shape, hasPair, analysis);
                },
                Qt::QueuedConnection);
    }

private:
    SpreadScanner *scanner;
    quint64 generation;
    int page;
    QByteArray pageData;
    QByteArray previousData;
    SpreadJoin::DetectorParams params;
};

SpreadScanner::SpreadScanner(QObject *parent)
    : QObject(parent)
{
    // One page after the other, in the order they were queued: the grouping is
    // rebuilt from a prefix, so the answers have to arrive in page order. The
    // worker stays at low priority so decoding pages of the book never competes
    // with the page on screen.
    pool.setMaxThreadCount(1);
    pool.setThreadPriority(QThread::LowPriority);
}

SpreadScanner::~SpreadScanner()
{
    generation.fetch_add(1);
    pool.waitForDone();
}

void SpreadScanner::reset()
{
    generation.fetch_add(1);
}

void SpreadScanner::enqueue(int page, const QByteArray &pageData, const QByteArray &previousData)
{
    if (pageData.isEmpty()) {
        return;
    }
    pool.start(new ScanJob(this, generation.load(), page, pageData, previousData, params));
}

void SpreadScanner::setParams(const SpreadJoin::DetectorParams &newParams)
{
    params = newParams;
}

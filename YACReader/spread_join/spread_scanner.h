#ifndef SPREAD_SCANNER_H
#define SPREAD_SCANNER_H

#include "spread_detector.h"

#include <QByteArray>
#include <QObject>
#include <QThreadPool>

#include <atomic>

// spread-join: the background half of "join page manga spreads".
//
// Pages are measured one after the other on a single worker, in the order the
// caller queues them, so the grouping can be rebuilt from a prefix that only
// grows. A page that cannot be half of a spread (a vertical strip, a landscape
// page) is rejected from its header alone and never decoded; the others are
// decoded downscaled: 1024 pixels tall is enough for the overlap search, and
// JPEG can be decoded at that size directly.
class SpreadScanner : public QObject
{
    Q_OBJECT
public:
    explicit SpreadScanner(QObject *parent = nullptr);
    ~SpreadScanner() override;

    // Drops every job that has not started yet and forgets the cached page.
    void reset();
    // Detection thresholds. Copied into every job when it is queued, so changing
    // them mid-scan never races the worker. Callers reset() and rescan after it.
    void setParams(const SpreadJoin::DetectorParams &params);
    // `previousData` may be empty for the first page of the comic.
    void enqueue(int page, const QByteArray &pageData, const QByteArray &previousData);

signals:
    // `analysis` is the seam analysis of this page and the previous one. For the
    // first page of the comic it is the default (not continuous) value and
    // `hasPair` is false.
    void pageScanned(int page, const SpreadJoin::PageShape &shape, bool hasPair,
                     const SpreadJoin::SpreadAnalysis &analysis);

private:
    class ScanJob;

    QThreadPool pool;
    std::atomic<quint64> generation { 0 };
    SpreadJoin::DetectorParams params;
    // Only the single worker thread touches this cache, and only the job it is
    // running. It saves decoding page k twice, as page k and as the previous page
    // of the job for k + 1.
    QByteArray cachedData;
    QImage cachedImage;
    QSize cachedSize;
    int cachedPage = -1;
    quint64 cachedGeneration = 0;

    friend class ScanJob;
};

#endif // SPREAD_SCANNER_H

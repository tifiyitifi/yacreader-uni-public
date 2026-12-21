#include "continuous_page_provider.h"

#include "render.h"
#include "spread_join/spread_compose.h"

#include <QRunnable>
#include <QThread>
#include <QTransform>

#include <utility>

namespace {
// Keep a few pages beyond the requested window cached so a small scroll back
// does not force an immediate re-decode.
constexpr int kEvictMargin = 2;

// spread-join: the scan reports one page at a time, so most of these arrays only
// add one entry. Rebuilding every composed pair on each report would flash the
// layout, so only pairs whose analysis actually changed are dropped.
bool samePair(const SpreadJoin::SpreadAnalysis &a, const SpreadJoin::SpreadAnalysis &b)
{
    return a.continuous == b.continuous && a.overlap == b.overlap && a.seamSide == b.seamSide &&
            a.trimA == b.trimA && a.trimB == b.trimB;
}

bool samePairs(const QVector<SpreadJoin::SpreadAnalysis> &first, const QVector<SpreadJoin::SpreadAnalysis> &second)
{
    if (first.size() != second.size()) {
        return false;
    }
    for (int index = 0; index < first.size(); ++index) {
        if (!samePair(first.at(index), second.at(index))) {
            return false;
        }
    }
    return true;
}
}

// Decodes one page off the GUI thread (load + rotate + filters, matching
// PageRender), then hands the result to the provider through a queued
// invocation. The provider is the invocation context, so a result for a
// destroyed provider is dropped; the provider's destructor waits for running
// tasks, keeping the raw pointer valid for the duration of run().
class PageDecodeTask : public QRunnable
{
public:
    PageDecodeTask(ContinuousPageProvider *provider, int pageIndex, quint64 generation,
                   QByteArray rawData, int rotation, int brightness, int contrast, int gamma)
        : m_provider(provider),
          m_pageIndex(pageIndex),
          m_generation(generation),
          m_rawData(std::move(rawData)),
          m_rotation(rotation),
          m_brightness(brightness),
          m_contrast(contrast),
          m_gamma(gamma)
    {
        setAutoDelete(true);
    }

    void run() override
    {
        QImage img;
        img.loadFromData(m_rawData);

        if (!img.isNull() && m_rotation > 0) {
            QTransform t;
            t.rotate(m_rotation);
            img = img.transformed(t, Qt::SmoothTransformation);
        }

        if (!img.isNull()) {
            // Same filters, same order as Render: brightness, contrast, gamma.
            BrightnessFilter(m_brightness).setFilter(img).swap(img);
            ContrastFilter(m_contrast).setFilter(img).swap(img);
            GammaFilter(m_gamma).setFilter(img).swap(img);
        }

        ContinuousPageProvider *provider = m_provider;
        const int pageIndex = m_pageIndex;
        const quint64 generation = m_generation;

        QMetaObject::invokeMethod(
                provider,
                [provider, pageIndex, generation, img = std::move(img)]() mutable {
                    provider->deliverDecodedImage(pageIndex, generation, std::move(img));
                },
                Qt::QueuedConnection);
    }

private:
    ContinuousPageProvider *m_provider;
    int m_pageIndex;
    quint64 m_generation;
    QByteArray m_rawData;
    int m_rotation;
    int m_brightness;
    int m_contrast;
    int m_gamma;
};

ContinuousPageProvider::ContinuousPageProvider(QObject *parent)
    : QObject(parent)
{
    // Leave headroom for the scaling pool and the rest of the app.
    decodePool.setMaxThreadCount(std::max(1, QThread::idealThreadCount() / 2));
}

ContinuousPageProvider::~ContinuousPageProvider()
{
    decodePool.clear();
    decodePool.waitForDone();
}

void ContinuousPageProvider::setRender(Render *r)
{
    if (render == r) {
        return;
    }

    if (render) {
        disconnect(render, QOverload<int>::of(&Render::imageLoaded), this, &ContinuousPageProvider::onRawDataReady);
    }

    render = r;

    if (render) {
        connect(render, QOverload<int>::of(&Render::imageLoaded), this, &ContinuousPageProvider::onRawDataReady);
    }

    invalidateAll();
}

void ContinuousPageProvider::setNumPages(int numPages)
{
    numPagesValue = std::max(0, numPages);
    joinedAnalyses.clear();
    invalidateAll();
}

void ContinuousPageProvider::reset()
{
    numPagesValue = 0;
    requestedFirst = 0;
    requestedLast = -1;
    rawDataReady.clear();
    joinedAnalyses.clear();
    invalidateAll();
}

bool ContinuousPageProvider::setJoinedSpreads(const QVector<SpreadJoin::SpreadAnalysis> &analyses)
{
    if (samePairs(joinedAnalyses, analyses)) {
        return false;
    }

    // Keep the composed picture of every pair whose analysis did not change: the
    // scan only appends results, and recomposing the visible pairs on every
    // scanned page would make the strip flicker.
    QHash<int, QImage> previous = joinedCache;
    joinedCache.clear();
    const int kept = qMin(joinedAnalyses.size(), analyses.size());
    for (int start = 0; start < kept; ++start) {
        if (samePair(joinedAnalyses.at(start), analyses.at(start))) {
            auto entry = previous.constFind(start);
            if (entry != previous.constEnd()) {
                joinedCache.insert(start, entry.value());
            }
        }
    }

    joinedAnalyses = analyses;

    // When the halves are already decoded, the new picture can be built right
    // away; otherwise the delivery of the second half does it.
    for (int start = 0; start < joinedAnalyses.size(); ++start) {
        if (!joinedAnalyses.at(start).continuous || joinedCache.contains(start)) {
            continue;
        }
        if (composeJoinedPair(start)) {
            emit pageReady(start);
        }
    }
    return true;
}

bool ContinuousPageProvider::pageStartsJoinedSpread(int page) const
{
    return page >= 0 && page < joinedAnalyses.size() && joinedAnalyses.at(page).continuous;
}

bool ContinuousPageProvider::pageIsHidden(int page) const
{
    return page > 0 && page - 1 < joinedAnalyses.size() && joinedAnalyses.at(page - 1).continuous;
}

int ContinuousPageProvider::slotStartFor(int page) const
{
    return pageIsHidden(page) ? page - 1 : page;
}

void ContinuousPageProvider::setRotation(int degrees)
{
    int normalized = degrees % 360;
    if (normalized < 0) {
        normalized += 360;
    }
    if (rotation == normalized) {
        return;
    }
    rotation = normalized;
    invalidateAll();
}

void ContinuousPageProvider::setFilters(int brightness, int contrast, int gamma)
{
    if (brightnessLevel == brightness && contrastLevel == contrast && gammaLevel == gamma) {
        return;
    }
    brightnessLevel = brightness;
    contrastLevel = contrast;
    gammaLevel = gamma;
    invalidateAll();
}

void ContinuousPageProvider::invalidate()
{
    invalidateAll();
}

void ContinuousPageProvider::requestRange(int firstPage, int lastPage)
{
    if (!render || numPagesValue <= 0) {
        return;
    }

    firstPage = qBound(0, firstPage, numPagesValue - 1);
    lastPage = qBound(0, lastPage, numPagesValue - 1);
    if (lastPage < firstPage) {
        return;
    }

    requestedFirst = firstPage;
    requestedLast = lastPage;

    // The window is expressed in source pages, but a pair is one slot: keep and
    // decode both halves whenever either of them is in it.
    const int keepMin = std::max(0, slotStartFor(firstPage) - kEvictMargin);
    const int keepMax = std::min(numPagesValue - 1, slotStartFor(lastPage) + 1 + kEvictMargin);

    // Evict cached pages and composed pairs outside the kept window.
    for (auto it = cache.begin(); it != cache.end();) {
        if (it.key() < keepMin || it.key() > keepMax) {
            it = cache.erase(it);
        } else {
            ++it;
        }
    }
    for (auto it = joinedCache.begin(); it != joinedCache.end();) {
        if (it.key() < keepMin || it.key() > keepMax) {
            it = joinedCache.erase(it);
        } else {
            ++it;
        }
    }

    // Schedule decode for the slots in the window: a pair start stands for both
    // of its pages, a hidden page never decodes on its own.
    for (int i = firstPage; i <= lastPage; ++i) {
        const int start = slotStartFor(i);
        requestDecode(start);
        if (pageStartsJoinedSpread(start)) {
            requestDecode(start + 1);
        }
    }
}

void ContinuousPageProvider::requestDecode(int pageIndex)
{
    if (pageIndex < 0 || pageIndex >= numPagesValue) {
        return;
    }
    if (rawDataReady.contains(pageIndex) && !cache.contains(pageIndex) && !pending.contains(pageIndex)) {
        scheduleDecode(pageIndex);
    }
}

const QImage *ContinuousPageProvider::image(int pageIndex) const
{
    // The second half of a pair has no slot of its own.
    if (pageIsHidden(pageIndex)) {
        return nullptr;
    }

    auto joined = joinedCache.constFind(pageIndex);
    if (joined != joinedCache.constEnd() && !joined.value().isNull()) {
        return &joined.value();
    }

    auto it = cache.constFind(pageIndex);
    if (it == cache.constEnd() || it.value().isNull()) {
        return nullptr;
    }
    return &it.value();
}

bool ContinuousPageProvider::composeJoinedPair(int start)
{
    if (!pageStartsJoinedSpread(start) || start + 1 >= numPagesValue) {
        return false;
    }

    auto first = cache.constFind(start);
    auto second = cache.constFind(start + 1);
    if (first == cache.constEnd() || second == cache.constEnd() || first.value().isNull() || second.value().isNull()) {
        return false;
    }

    const SpreadJoin::SpreadAnalysis &analysis = joinedAnalyses.at(start);
    const bool pageAOnLeft = analysis.seamSide != SpreadJoin::SeamSide::BOnLeft;
    joinedCache.insert(start, SpreadJoin::composeSpread(first.value(), second.value(), rotation, pageAOnLeft, analysis.trimA, analysis.trimB, analysis.overlap));
    return true;
}

void ContinuousPageProvider::onRawDataReady(int page)
{
    if (page >= 0) {
        rawDataReady.insert(page);
    }

    // A page belongs to a slot: the first half of a pair asks for the second one
    // too, and the second half waits for the first.
    const int start = slotStartFor(page);
    if (start < requestedFirst || start > requestedLast + 1) {
        return;
    }

    requestDecode(start);
    if (pageStartsJoinedSpread(start)) {
        requestDecode(start + 1);
    }
}

void ContinuousPageProvider::scheduleDecode(int pageIndex)
{
    if (!render || pageIndex < 0 || pageIndex >= numPagesValue) {
        return;
    }

    const QByteArray rawData = render->getRawPage(pageIndex);
    if (rawData.isEmpty()) {
        return; // raw bytes not loaded yet; onRawDataReady will retrigger us
    }

    pending.insert(pageIndex);

    auto *task = new PageDecodeTask(this, pageIndex, generation, rawData,
                                    rotation, brightnessLevel, contrastLevel, gammaLevel);
    decodePool.start(task);
}

void ContinuousPageProvider::deliverDecodedImage(int pageIndex, quint64 generationValue, QImage decoded)
{
    pending.remove(pageIndex);

    if (generationValue != generation || decoded.isNull()) {
        return;
    }

    // Ignore results that fell outside the current window while decoding.
    if (pageIndex < std::max(0, requestedFirst - kEvictMargin) || pageIndex > requestedLast + kEvictMargin + 1) {
        return;
    }

    cache.insert(pageIndex, std::move(decoded));

    // spread-join: a pair is published as one picture, and only once both halves
    // are there. Publishing the first half alone would reflow the layout twice.
    if (pageStartsJoinedSpread(pageIndex) || pageIsHidden(pageIndex)) {
        const int start = slotStartFor(pageIndex);
        if (composeJoinedPair(start)) {
            emit pageReady(start);
        }
        return;
    }

    emit pageReady(pageIndex);
}

void ContinuousPageProvider::invalidateAll()
{
    ++generation;
    cache.clear();
    joinedCache.clear();
    pending.clear();
    decodePool.clear();
}

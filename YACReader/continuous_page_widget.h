#ifndef CONTINUOUS_PAGE_WIDGET_H
#define CONTINUOUS_PAGE_WIDGET_H

#include "page_edit/cut_colors.h"
#include "page_edit/page_edit_plan.h"
#include "themable.h"

#include <QHash>
#include <QImage>
#include <QList>
#include <QSet>
#include <QSize>
#include <QThreadPool>
#include <QVector>
#include <QWidget>

class Render;
class ContinuousViewModel;
class ContinuousPageProvider;

class ContinuousPageWidget : public QWidget, protected Themable, protected YACReader::PageEdit::CutColorable
{
    Q_OBJECT
public:
    explicit ContinuousPageWidget(QWidget *parent = nullptr);
    ~ContinuousPageWidget() override;

    void setRender(Render *r);
    void setProvider(ContinuousPageProvider *provider);
    void setViewModel(ContinuousViewModel *viewModel);
    void reset();

    // page-edit: the cut overlay of the pages on screen, by absolute page index.
    // They are drawn with the same marks the paged reader uses.
    void setPageStates(const QHash<int, YACReader::PageEdit::PageOverlayState> &states);
    // The two mark colours the pages draw with, as the settings hold them.
    const YACReader::PageEdit::CutColors &cutColors() const { return colors; }

    bool hasHeightForWidth() const override;
    int heightForWidth(int w) const override;
    QSize sizeHint() const override;

    // Delivers the result of a background scaling task. Runs on the GUI thread
    // (queued invocation). Public because the worker lambda is not a friend.
    void deliverScaledImage(int pageIndex, quint64 generation, QImage scaledImage,
                            qint64 sourceCacheKey, QSize sourceSize, QSize targetSize,
                            QSize targetPixelSize, qreal devicePixelRatio);

    // The rectangle a page occupies in this widget's coordinates. The manual
    // cut's whole page lays its cut layer on top of the strip, so it needs the
    // same rectangle the pages are painted in.
    QRect pageRectFor(int pageIndex) const;

public slots:
    void onPageAvailable(int absolutePageIndex);
    void invalidateScaledImageCache();

protected:
    void paintEvent(QPaintEvent *event) override;
    void resizeEvent(QResizeEvent *event) override;
    void applyTheme(const Theme &theme) override;
    void applyCutColors(const YACReader::PageEdit::CutColors &colors) override;

private:
    struct ScaledPageCacheEntry {
        qint64 sourceCacheKey = 0;
        QSize sourceSize;
        QSize targetSize;
        QSize targetPixelSize;
        qreal targetDevicePixelRatio = 1.0;
        QImage scaledImage;
    };

    struct ScaledPageCache {
        int effectiveWidth = -1;
        QHash<int, ScaledPageCacheEntry> pages;

        void invalidateAll()
        {
            effectiveWidth = -1;
            pages.clear();
        }

        void invalidateForWidth(int width)
        {
            if (effectiveWidth != width) {
                effectiveWidth = width;
                pages.clear();
            }
        }

        void invalidatePage(int pageIndex)
        {
            pages.remove(pageIndex);
        }

        void keepOnlyRange(int minPageIndex, int maxPageIndex)
        {
            if (pages.isEmpty()) {
                return;
            }

            QList<int> keysToRemove;
            keysToRemove.reserve(pages.size());
            for (auto it = pages.constBegin(); it != pages.constEnd(); ++it) {
                if (it.key() < minPageIndex || it.key() > maxPageIndex) {
                    keysToRemove.append(it.key());
                }
            }

            for (int key : keysToRemove) {
                pages.remove(key);
            }
        }
    };

    // Identity of an in-flight scaling request. Includes sourceCacheKey so a
    // request for re-rendered (same-size) page content is not confused with an
    // older one still in flight.
    struct ScaleRequestKey {
        qint64 sourceCacheKey = 0;
        QSize targetPixelSize;
        qreal devicePixelRatio = 1.0;
        quint64 generation = 0;

        bool operator==(const ScaleRequestKey &other) const
        {
            return sourceCacheKey == other.sourceCacheKey && targetPixelSize == other.targetPixelSize && qFuzzyCompare(devicePixelRatio, other.devicePixelRatio) && generation == other.generation;
        }
    };

    // Returns a cached, still-valid scaled image for the page, or nullptr.
    const QImage *cachedScaledImage(int pageIndex, const QImage *source, const QSize &targetSize, const QSize &targetPixelSize, qreal dpr) const;
    // Schedules a high-quality scale of the page on the background pool.
    void enqueueScale(int pageIndex, const QImage *source, const QSize &targetSize, const QSize &targetPixelSize, qreal dpr);
    // Drops the whole scaled cache and discards/ignores any in-flight work.
    void resetScaledCache();
    // Page range to keep cached / preload, derived from the real viewport
    // (not the paint dirty rect, which can be a single page).
    void managedPageRange(int &minPageIndex, int &maxPageIndex) const;

    Render *render = nullptr;
    ContinuousPageProvider *provider = nullptr;
    ContinuousViewModel *continuousViewModel = nullptr;
    ScaledPageCache scaledPageCache;
    QHash<int, YACReader::PageEdit::PageOverlayState> pageStates;
    YACReader::PageEdit::CutColors colors;

    // Bumped whenever the cache is invalidated; results from older generations
    // are discarded when they arrive from the background pool.
    quint64 cacheGeneration = 0;
    QHash<int, ScaleRequestKey> pendingScaleRequests;
    QThreadPool scalePool;
};

#endif // CONTINUOUS_PAGE_WIDGET_H

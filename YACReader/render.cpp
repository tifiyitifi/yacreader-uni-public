#include "render.h"

#include "comic_db.h"
#include "configuration.h"
#include "spread_join/spread_compose.h"
#include "spread_join/spread_override_store.h"
#include "spread_join/spread_scanner.h"
#include "spread_join/spread_state_store.h"
#include "version.h"
#include "webtoon/webtoon_cache.h"
#include "webtoon/webtoon_detector.h"
#include "webtoon/webtoon_measurement_log.h"
#include "webtoon/webtoon_scanner.h"
#include "webtoon/webtoon_slice_image.h"
#include "yacreader_global_gui.h"

#include <QApplication>
#include <QBuffer>
#include <QByteArray>
#include <QColor>
#include <QDateTime>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QImage>
#include <QImageReader>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QList>
#include <QPainter>
#include <QPixmap>
#include <QSaveFile>
#include <QSet>
#include <QStringConverter>
#include <QTextStream>
#include <QThread>
#include <QTimer>

#include <algorithm>
#include <cmath>
#include <utility>

namespace {
// webtoon: one page this tall for its width is a strip on its own, whatever the
// rest of the book looks like. This is what keeps a title page from talking a
// long strip out of its classification.
constexpr qreal kClearlyStripAspect = 4.0;
// webtoon: below this many measured pages, a couple of short pages are enough to
// push shortFraction over its threshold. Wait for a few more before letting a
// page-manga verdict stand.
constexpr int kMinPagesForShortDecision = 4;
// webtoon: how many pages ahead of the reader the pre-scan measures. The page it
// is about to turn to is cut with both of its neighbours known; past this many
// pages the rest of the book is swept in the background and does not chase the
// reader, so a jump only ever throws away this much work.
constexpr int kWebtoonLookaheadPages = 20;

bool clearlyAStrip(const QVector<Webtoon::PageShape> &shapes)
{
    for (const Webtoon::PageShape &shape : shapes) {
        if (shape.isValid() && shape.aspect() >= kClearlyStripAspect) {
            return true;
        }
    }
    return false;
}

// A comic hands itself back to the GUI thread as soon as it has finished loading (see
// Comic::process), so the thread of a loaded comic is the application's own. Quitting or
// waiting on that one ends the reader's event loop, which looks exactly like closing the
// window. Only a comic that is still running in a thread of its own is stopped and waited
// for; the others are deleted where they are, which closes their archive just the same.
void deleteComicObject(Comic *comic)
{
    if (comic == nullptr) {
        return;
    }

    QThread *thread = comic->thread();
    const bool runsInOwnThread = thread != nullptr && thread != QCoreApplication::instance()->thread() && thread != QThread::currentThread();

    if (!runsInOwnThread) {
        delete comic;
        return;
    }

    comic->deleteLater();
    thread->quit();
    thread->wait();
}

}

template<class T>
inline const T &kClamp(const T &x, const T &low, const T &high)
{
    if (x < low)
        return low;
    else if (high < x)
        return high;
    else
        return x;
}

namespace {

// only the header of the image is read, the image is not decoded
QSize imageSizeFromData(const QByteArray &data)
{
    if (data.isEmpty()) {
        return { };
    }
    QBuffer buffer;
    buffer.setData(data);
    if (!buffer.open(QIODevice::ReadOnly)) {
        return { };
    }
    QImageReader reader(&buffer);
    return reader.size();
}

bool coverIsSinglePageSetting()
{
    return Configuration::getConfiguration().getSettings()->value(COVER_IS_SP, true).toBool();
}

} // namespace

inline int changeBrightness(int value, int brightness)
{
    return kClamp(value + brightness * 255 / 100, 0, 255);
}

inline int changeContrast(int value, int contrast)
{
    return kClamp(((value - 127) * contrast / 100) + 127, 0, 255);
}

inline int changeGamma(int value, int gamma)
{
    return kClamp(int(pow(value / 255.0, 100.0 / gamma) * 255), 0, 255);
}

inline int changeUsingTable(int value, const int table[])
{
    return table[value];
}

template<int operation(int, int)>
static QImage changeImage(const QImage &image, int value)
{
    QImage im = image;
    im.detach();
    if (im.colorCount() == 0) /* truecolor */
    {
        if (im.format() != QImage::Format_RGB32) /* just in case */
            im = im.convertToFormat(QImage::Format_RGB32);
        int table[256];
        for (int i = 0;
             i < 256;
             ++i)
            table[i] = operation(i, value);
        if (im.hasAlphaChannel()) {
            for (int y = 0;
                 y < im.height();
                 ++y) {
                QRgb *line = reinterpret_cast<QRgb *>(im.scanLine(y));
                for (int x = 0;
                     x < im.width();
                     ++x)
                    line[x] = qRgba(changeUsingTable(qRed(line[x]), table),
                                    changeUsingTable(qGreen(line[x]), table),
                                    changeUsingTable(qBlue(line[x]), table),
                                    changeUsingTable(qAlpha(line[x]), table));
            }
        } else {
            for (int y = 0;
                 y < im.height();
                 ++y) {
                QRgb *line = reinterpret_cast<QRgb *>(im.scanLine(y));
                for (int x = 0;
                     x < im.width();
                     ++x)
                    line[x] = qRgb(changeUsingTable(qRed(line[x]), table),
                                   changeUsingTable(qGreen(line[x]), table),
                                   changeUsingTable(qBlue(line[x]), table));
            }
        }
    } else {
        QVector<QRgb> colors = im.colorTable();
        for (int i = 0;
             i < im.colorCount();
             ++i)
            colors[i] = qRgb(operation(qRed(colors[i]), value),
                             operation(qGreen(colors[i]), value),
                             operation(qBlue(colors[i]), value));
        im.setColorTable(colors);
    }
    return im;
}

// brightness is multiplied by 100 in order to avoid floating point numbers
QImage changeBrightness(const QImage &image, int brightness)
{
    if (brightness == 0) // no change
        return image;
    return changeImage<changeBrightness>(image, brightness);
}

// contrast is multiplied by 100 in order to avoid floating point numbers
QImage changeContrast(const QImage &image, int contrast)
{
    if (contrast == 100) // no change
        return image;
    return changeImage<changeContrast>(image, contrast);
}

// gamma is multiplied by 100 in order to avoid floating point numbers
QImage changeGamma(const QImage &image, int gamma)
{
    if (gamma == 100) // no change
        return image;
    return changeImage<changeGamma>(image, gamma);
}

//-----------------------------------------------------------------------------
// MeanNoiseReductionFilter
//-----------------------------------------------------------------------------

MeanNoiseReductionFilter::MeanNoiseReductionFilter(enum NeighborghoodSize ns)
    : neighborghoodSize(ns)
{
}

QImage MeanNoiseReductionFilter::setFilter(const QImage &image)
{
    int width = image.width();
    int height = image.height();
    QImage result(width, height, image.format());
    int filterSize = sqrt((float)neighborghoodSize);
    int bound = filterSize / 2;
    QRgb pix;
    int r, g, b;
    for (int j = bound; j < height - bound; j++) {
        for (int i = bound; i < width - bound; i++) {
            r = g = b = 0;
            for (int y = j - bound; y <= j + bound; y++) {
                for (int x = i - bound; x <= i + bound; x++) {
                    pix = image.pixel(x, y);
                    r += qRed(pix);
                    g += qGreen(pix);
                    b += qBlue(pix);
                }
            }
            result.setPixel(i, j, QColor(r / neighborghoodSize, g / neighborghoodSize, b / neighborghoodSize).rgb());
            // qDebug((QString::number(redChannel.at(4))+" "+QString::number(greenChannel.at(4))+" "+QString::number(blueChannel.at(4))).toAscii());
            // qDebug((QString::number(redChannel.size())+" "+QString::number(greenChannel.size())+" "+QString::number(blueChannel.size())).toAscii());
        }
    }
    return result;
}

//-----------------------------------------------------------------------------
// MedianNoiseReductionFilter
//-----------------------------------------------------------------------------

MedianNoiseReductionFilter::MedianNoiseReductionFilter(enum NeighborghoodSize ns)
    : neighborghoodSize(ns)
{
}

QImage MedianNoiseReductionFilter::setFilter(const QImage &image)
{
    int width = image.width();
    int height = image.height();
    QImage result(width, height, image.format());
    int filterSize = sqrt((float)neighborghoodSize);
    int bound = filterSize / 2;
    QRgb pix;
    QList<int> redChannel;
    QList<int> greenChannel;
    QList<int> blueChannel;
    for (int j = bound; j < height - bound; j++) {
        for (int i = bound; i < width - bound; i++) {
            redChannel.clear();
            greenChannel.clear();
            blueChannel.clear();
            for (int y = j - bound; y <= j + bound; y++) {
                for (int x = i - bound; x <= i + bound; x++) {
                    pix = image.pixel(x, y);
                    redChannel.push_back(qRed(pix));
                    greenChannel.push_back(qGreen(pix));
                    blueChannel.push_back(qBlue(pix));
                }
            }

            std::sort(redChannel.begin(), redChannel.end());
            std::sort(greenChannel.begin(), greenChannel.end());
            std::sort(blueChannel.begin(), blueChannel.end());
            result.setPixel(i, j, QColor(redChannel.at(4), greenChannel.at(4), blueChannel.at(4)).rgb());
        }
    }
    return result;
}

//-----------------------------------------------------------------------------
// BrightnessFilter
//-----------------------------------------------------------------------------
BrightnessFilter::BrightnessFilter(int l)
    : ImageFilter()
{
    level = l;
}

QImage BrightnessFilter::setFilter(const QImage &image)
{
    /*int width = image.width();
        int height = image.height();
        QImage result(width,height,image.format());

        for(int j=0;j<height;j++){
                for(int i=0;i<width;i++){
                        result.setPixel(i,j,QColor(image.pixel(i,j)).light(level).rgb());
                }
        }
        return result;*/
    if (level == -1) {
        QSettings settings(YACReader::getSettingsPath() + "/YACReader.ini", QSettings::IniFormat);
        return changeBrightness(image, settings.value(BRIGHTNESS, 0).toInt());
    } else {
        return changeBrightness(image, level);
    }
}

//-----------------------------------------------------------------------------
// ContrastFilter
//-----------------------------------------------------------------------------
ContrastFilter::ContrastFilter(int l)
    : ImageFilter()
{
    level = l;
}

QImage ContrastFilter::setFilter(const QImage &image)
{
    /*int width = image.width();
        int height = image.height();
        QImage result(width,height,image.format());

        int min,max,v;
        min = 0;
        max = 255;
        int sum = 0;

        QVector<int> hist(256,0);

        for(int j=0;j<height;j++){
                for(int i=0;i<width;i++){
                        hist[QColor(image.pixel(i,j)).lightness()]++;
                        sum++;
                }
        }

        long double count = sum;
        long double new_count = 0.0;
        long double percentage,next_percentage;

        for (int i = 0; i < 254; i++)
        {
                new_count += hist[i];
                percentage = new_count/count;
                next_percentage = (new_count+hist[i+1])/count;
                if(fabs (percentage - 0.006) < fabs (next_percentage - 0.006))
                {
                        min = i+1;
                        break;
                }
        }

        new_count=0.0;
        for (int i = 255; i > 1; i--)
        {
                new_count += hist[i];
                percentage = new_count/count;
                next_percentage = (new_count+hist[i-1])/count;
                if(fabs (percentage - 0.006) < fabs (next_percentage - 0.006))
                {
                        max = i-1;
                        break;
                }
        }
        QColor c;
        int range = max - min;
        for(int j=0;j<height;j++){
                for(int i=0;i<width;i++){
                        c = QColor(image.pixel(i,j));
                        result.setPixel(i,j,c.light(((c.lightness()-min)/range*1.0)*255).rgb());
                }
        }

        return result;*/
    if (level == -1) {
        QSettings settings(YACReader::getSettingsPath() + "/YACReader.ini", QSettings::IniFormat);
        return changeContrast(image, settings.value(CONTRAST, 100).toInt());
    } else {
        return changeContrast(image, level);
    }
}
//-----------------------------------------------------------------------------
// ContrastFilter
//-----------------------------------------------------------------------------
GammaFilter::GammaFilter(int l)
    : ImageFilter()
{
    level = l;
}

QImage GammaFilter::setFilter(const QImage &image)
{
    if (level == -1) {
        QSettings settings(YACReader::getSettingsPath() + "/YACReader.ini", QSettings::IniFormat);
        return changeGamma(image, settings.value(GAMMA, 100).toInt());
    } else {
        return changeGamma(image, level);
    }
}

//-----------------------------------------------------------------------------
// PageRender
//-----------------------------------------------------------------------------
PageRender::PageRender()
    : QThread(), numPage(-1), sliceIndex(0), transform(0)
{
}
PageRender::PageRender(Render *r, int np, int slice, const QByteArray &rd, QImage *p, unsigned int d, QVector<ImageFilter *> f, const QVector<Webtoon::Slice> &b, quint8 t)
    : QThread(),
      numPage(np),
      sliceIndex(slice),
      data(rd),
      page(p),
      degrees(d),
      filters(f),
      bands(b),
      transform(t),
      render(r)
{
}

void PageRender::run()
{
    QMutexLocker locker(&(render->mutex));

    // webtoon: a page is decoded once and shared by all of its slices; only the
    // band is copied out. A slice that crosses the seam between two joined pages
    // is made of two bands, stacked in stored orientation before rotating them,
    // so the slice table, which is in stored coordinates, stays valid whatever
    // the rotation is.
    QImage img;
    if (bands.isEmpty()) {
        // Not a sliced page: the whole page, as the page manga and continuous
        // scroll paths read it.
        img = render->decodedSourcePage(numPage);
        if (img.isNull()) {
            img.loadFromData(data);
        }
    } else if (bands.size() == 1) {
        const Webtoon::Slice &band = bands.first();
        img = render->decodedSourcePage(band.sourcePage);
        if (img.isNull()) {
            img.loadFromData(render->rawDataForPage(band.sourcePage));
        }
        if (!img.isNull()) {
            const int top = qBound(0, band.top, img.height() - 1);
            const int bottom = qBound(top + 1, band.bottom, img.height());
            img = img.copy(0, top, img.width(), bottom - top);
        }
    } else {
        int width = 1;
        int height = 0;
        QVector<QImage> parts;
        for (const Webtoon::Slice &band : bands) {
            QImage part = render->decodedSourcePage(band.sourcePage);
            if (part.isNull()) {
                part.loadFromData(render->rawDataForPage(band.sourcePage));
            }
            if (part.isNull()) {
                parts.clear();
                break;
            }
            const int top = qBound(0, band.top, part.height() - 1);
            const int bottom = qBound(top + 1, band.bottom, part.height());
            part = part.copy(0, top, part.width(), bottom - top);
            width = qMax(width, part.width());
            height += part.height();
            parts.append(part);
        }
        if (!parts.isEmpty()) {
            img = QImage(width, height, QImage::Format_ARGB32_Premultiplied);
            img.fill(Qt::transparent);
            QPainter painter(&img);
            int y = 0;
            for (const QImage &part : std::as_const(parts)) {
                painter.drawImage(0, y, part);
                y += part.height();
            }
            painter.end();
        }
    }
    if (degrees > 0 || transform != 0) {
        // The page's own orientation first (the mirror, then the quarter turns),
        // then the book rotation on top of it: the two still add up.
        QTransform page;
        const int quarter = Webtoon::transformRotation(transform);
        if (quarter != 0) {
            page.rotate(quarter * 90); // Qt turns clockwise for a positive angle
        }
        if (Webtoon::transformMirrored(transform)) {
            QTransform mirror;
            mirror.scale(-1, 1);
            page = page * mirror;
        }
        QTransform m;
        if (degrees > 0) {
            m.rotate(int(degrees));
        }
        m = m * page;
        img = img.transformed(m, Qt::SmoothTransformation);
    }
    for (int i = 0; i < filters.size(); i++) {
        img = filters[i]->setFilter(img);
    }

    *page = img;

    emit pageReady(numPage);
}

//-----------------------------------------------------------------------------
// Render
//-----------------------------------------------------------------------------

Render::Render()
    : comic(nullptr), doublePage(false), doubleMangaPage(false), currentIndex(0), numLeftPages(4), numRightPages(4), loadedComic(false), imageRotation(0)
{
    int size = numLeftPages + numRightPages + 1;
    currentPageBufferedIndex = numLeftPages;
    for (int i = 0; i < size; i++) {
        buffer.push_back(new QImage());
        pageRenders.push_back(0);
    }

    filters.push_back(new BrightnessFilter());
    filters.push_back(new ContrastFilter());
    filters.push_back(new GammaFilter());

    // webtoon: the seam sample runs off the GUI thread, so opening a book never
    // waits for it. Every pair that arrives narrows the undecided case.
    webtoonScanner = new Webtoon::Scanner(this);
    // A sweep that asks a worker and never hears back stops the book: the two
    // counters sit still and nothing retries the job. The timer only looks; the
    // work itself is still done on the scan threads (H36).
    webtoonSweepWatchdog = new QTimer(this);
    webtoonSweepWatchdog->setInterval(10000);
    connect(webtoonSweepWatchdog, &QTimer::timeout, this, &Render::checkWebtoonSweepWatchdog);
    webtoonSweepWatchdog->start();
    // One worker for the pages a jump needs: the sequential loader keeps the
    // archive for the whole book, this one opens a page on its own.
    webtoonLoadPool.setMaxThreadCount(1);
    // spread-join: the scan starts after the page on screen has had its turn and
    // yields whenever a page is being decoded or turned. The timer only decides
    // when the next look is allowed; the scan itself still reads the pages in
    // order, so its verdicts and its resume point do not change.
    spreadStatePool.setMaxThreadCount(1);
    spreadScanDelayTimer = new QTimer(this);
    spreadScanDelayTimer->setSingleShot(true);
    connect(spreadScanDelayTimer, &QTimer::timeout, this, [this] {
        if (!spreadScanDeferred) {
            return;
        }
        if (!spreadScanActive() || !hasLoadedComic() || pagesReady.isEmpty()) {
            spreadScanDeferred = false;
            return;
        }
        if (anyPageRenderRunning()) {
            spreadScanDelayTimer->start(40);
            return;
        }
        spreadScanDeferred = false;
        requestSpreadScan();
    });
    connect(webtoonScanner, &Webtoon::Scanner::pairMeasured, this, [this](int pair, int seam) {
        if (webtoonDetectionDone) {
            // After the decision the sampler only learns the seams around the
            // reader, so the pages it walks can be read as one strip.
            onWebtoonJoinMeasured(pair, seam);
            return;
        }
        if (pair >= 0 && pair < webtoonSeams.size()) {
            webtoonSeams[pair] = seam;
        }
        if (webtoonPairsPending > 0) {
            --webtoonPairsPending;
        }
        if (webtoonPairsPending == 0) {
            decideWebtoon();
        }
    });
    connect(webtoonScanner, &Webtoon::Scanner::pageMeasured, this, &Render::onWebtoonPageMeasured);
}

Render::~Render()
{
    // A queued scan snapshot may still be writing to the store: finish it while
    // the key and the snapshot it captured are still alive, before the members
    // are destroyed.
    spreadStatePool.waitForDone();
    for (auto *pr : std::as_const(pageRenders)) {
        if (pr != nullptr && pr->wait()) {
            delete pr;
        }
    }

    // TODO move to share_ptr
    for (auto *filter : std::as_const(filters)) {
        delete filter;
    }

    // A page read on demand may still be in flight; it must not outlive the comic
    // it reads from.
    webtoonLoadPool.waitForDone();

    if (comic != nullptr) {
        comic->invalidate();
        deleteComicObject(comic);
        comic = nullptr;
    }
}
// Este método se encarga de forzar el renderizado de las páginas.
// Actualiza el buffer según es necesario.
// si la pagina actual no está renderizada, se lanza un hilo que la renderize (double or single page mode) y se emite una señal que indica que se está renderizando.
void Render::render()
{
    updateBuffer();

    const int wantedSlice = currentSliceIndex;

    // The buffer and pageRenders lists rotate together. A page that was being
    // prefetched can therefore become the current page while its render is
    // still in flight. Do not replace (or restart) that worker: it owns the
    // write to this buffer slot and must remain tracked until it finishes.
    PageRender *currentPageRender = pageRenders[currentPageBufferedIndex];
    if (currentPageRender != nullptr) {
        Q_ASSERT(currentPageRender->getNumPage() == currentIndex);
        if (currentPageRender->isRunning() || buffer[currentPageBufferedIndex]->isNull()) {
            emit processingPage();
            fillBuffer();
            return;
        }
        if (currentPageRender->getSlice() == wantedSlice) {
            prepareAvailablePage(currentIndex);
            fillBuffer();
            return;
        }
        // A step inside the same file page: the slot holds another band. The
        // worker has finished, so it can go before the slot is used again.
        delete currentPageRender;
        pageRenders[currentPageBufferedIndex] = nullptr;
        *buffer[currentPageBufferedIndex] = QImage();
    }

    if (buffer[currentPageBufferedIndex]->isNull()) {
        if (pagesReady.size() > 0) {
            const bool failedSlice = webtoonFailedSlices.contains(webtoonSliceKey(currentIndex, wantedSlice));
            if (pageIsReady(currentIndex) && !failedSlice) {
                const QVector<Webtoon::Slice> bands = displaySliceBandsOf(currentIndex, wantedSlice);
                pageRenders[currentPageBufferedIndex] = new PageRender(this, currentIndex, wantedSlice, rawDataForPage(currentIndex), buffer[currentPageBufferedIndex], imageRotation, filters, bands, sliceTransform(currentIndex, wantedSlice));
            } else if (failedSlice || webtoonPageUnavailable(currentIndex)) {
                // A stable terminal state (W89, 0043): the page cannot be shown,
                // and waiting would make it look like the book is still loading.
                // `updatePage` turns the empty buffer into "Page not available!".
                emit currentPageReady();
            } else
                // las páginas no están listas, y se están cargando en el cómic
                emit processingPage(); // para evitar confusiones esta señal debería llamarse de otra forma

            // si se ha creado un hilo para renderizar la página actual, se arranca
            if (pageRenders[currentPageBufferedIndex] != 0) {
                // se conecta la señal pageReady del hilo, con el SLOT prepareAvailablePage
                connect(pageRenders[currentPageBufferedIndex], &PageRender::pageReady, this, &Render::prepareAvailablePage);
                // se emite la señal de procesando, debido a que los hilos se arrancan aquí
                if (filters.size() > 0)
                    emit processingPage();
                pageRenders[currentPageBufferedIndex]->start();
                pageRenders[currentPageBufferedIndex]->setPriority(QThread::TimeCriticalPriority);
            } else
                // en qué caso sería necesario hacer esto??? //TODO: IMPORTANTE, puede que no sea necesario.
                emit processingPage();
        } else
            // no hay ninguna página lista para ser renderizada, es necesario esperar.
            emit processingPage();
    } else
    // la página actual está lista
    {
        // emit currentPageReady();
        // make prepareAvailablePage the only function that emits currentPageReady()
        prepareAvailablePage(currentIndex);
    }
    fillBuffer();
}

QPixmap *Render::getCurrentPage()
{
    // A peek is a look at rows the cut hides: it is not a slice, so it is shown
    // as it is and the next turn leaves it.
    if (webtoonPeeking) {
        auto page = new QPixmap();
        *page = QPixmap::fromImage(webtoonPeekImage);
        return page;
    }
    // spread-join: single page mode joins the halves of a detected spread into
    // one picture. This is the designed use of the option: wherever the reader
    // looks at one page at a time, a spread still has to be seen whole. When the
    // second half is not decoded yet composePair() returns null and the first
    // half is shown on its own until prepareAvailablePage() asks again.
    if (currentPairIsJoinedSpread()) {
        if (QPixmap *joined = composePair(doubleMangaPage, nullptr, nullptr)) {
            return joined;
        }
    }

    auto page = new QPixmap();
    *page = page->fromImage(*buffer[currentPageBufferedIndex + (shownSinglePage() - currentIndex)]);
    return page;
}

// the page that is shown when the current view is not shown as a double page.
// In double page mode it is the second page of the view if the first one cannot be rendered.
int Render::shownSinglePage() const
{
    if (!doublePage || !buffer[currentPageBufferedIndex]->isNull() || buffer[currentPageBufferedIndex + 1]->isNull()) {
        return currentIndex;
    }
    if (!currentDoublePageView().isDouble() || !pageCannotBeRendered(currentIndex)) {
        return currentIndex;
    }
    return currentIndex + 1;
}

// the page could not be extracted, or its render ended without an image
bool Render::pageCannotBeRendered(int page) const
{
    if (page >= 0 && page < failedPages.size() && failedPages[page]) {
        return true;
    }
    const int index = currentPageBufferedIndex + (page - currentIndex);
    if (index < 0 || index >= buffer.size()) {
        return false;
    }
    return buffer[index]->isNull() && pageRenders[index] != nullptr && pageRenders[index]->isFinished();
}

QPixmap *Render::getCurrentDoublePage(qreal *seamRatio, Qt::Orientation *seamOrientation)
{
    return composeDoublePage(false, seamRatio, seamOrientation);
}

QPixmap *Render::getCurrentDoubleMangaPage(qreal *seamRatio, Qt::Orientation *seamOrientation)
{
    return composeDoublePage(true, seamRatio, seamOrientation);
}

QPixmap *Render::composeDoublePage(bool manga, qreal *seamRatio, Qt::Orientation *seamOrientation)
{
    if (!currentPageIsDoublePage()) {
        return nullptr;
    }

    return composePair(manga, seamRatio, seamOrientation);
}

QPixmap *Render::composePair(bool manga, qreal *seamRatio, Qt::Orientation *seamOrientation)
{
    // spread-join: the grouping can already be a pair while the second page is
    // still being decoded. Show the first page alone until it arrives; the reader
    // is told again when it does.
    if (buffer[currentPageBufferedIndex]->isNull() || buffer[currentPageBufferedIndex + 1]->isNull()) {
        return nullptr;
    }

    // The verdict beats the scan, so a forced join draws with its own
    // geometry and a pair the reader split apart is never reached here.
    SpreadJoin::SpreadAnalysis effective;
    const SpreadJoin::SpreadAnalysis *analysis = nullptr;
    if (currentPairIsJoinedSpread()) {
        effective = effectiveAnalysis(currentIndex);
        analysis = &effective;
    }

    // spread-join: when the pixels prove the two pages are one picture, that
    // order wins over the reading direction. The reader wants the artwork whole;
    // left-to-right or right-to-left only decides how pages that were not
    // recognised as a spread are ordered. One comic can therefore pair one
    // spread left to right and the next one right to left, which is exactly what
    // a digital export in drawing order produces.
    const bool pageAOnLeft = analysis != nullptr ? analysis->seamSide != SpreadJoin::SeamSide::BOnLeft : !manga;

    const QImage composed = SpreadJoin::composeSpread(
            *buffer[currentPageBufferedIndex], *buffer[currentPageBufferedIndex + 1], imageRotation,
            pageAOnLeft,
            analysis != nullptr ? analysis->trimA : 0,
            analysis != nullptr ? analysis->trimB : 0,
            analysis != nullptr ? analysis->overlap : 0,
            seamRatio, seamOrientation);
    return composed.isNull() ? nullptr : new QPixmap(QPixmap::fromImage(composed));
}

const QImage *Render::bufferedImage(int absolutePageIndex) const
{
    int offset = absolutePageIndex - currentIndex;
    int pos = currentPageBufferedIndex + offset;
    if (pos < 0 || pos >= buffer.size()) {
        return nullptr;
    }
    const QImage *img = buffer[pos];
    return (img && !img->isNull()) ? img : nullptr;
}

bool Render::currentPageIsDoublePage()
{
    // webtoon: a slice is a single page by definition; pairing two slices would
    // show two unrelated bands side by side.
    if (isWebtoonActive()) {
        return false;
    }
    // page-edit: the preview only pairs pages it keeps.
    if (!visiblePages.isEmpty() && (!pageVisible(currentIndex) || !pageVisible(currentIndex + 1))) {
        return false;
    }

    ensureSpreadUnitsCurrent();
    if (spreadJoinActive()) {
        // spread-join: only the first page of a unit opens that unit. A stale
        // navigation history can leave the index on the second half, and pairing
        // from there would draw (i, i+1) instead of the unit's own pages.
        if (const QVector<int> *unit = unitForPage(currentIndex)) {
            return unit->size() == 2 && unit->first() == currentIndex;
        }
    }

    if (!currentDoublePageView().isDouble()) {
        return false;
    }
    return !buffer[currentPageBufferedIndex]->isNull() && !buffer[currentPageBufferedIndex + 1]->isNull();
}

void Render::setRotation(int degrees)
{
    Q_UNUSED(degrees)
}

// spread-join -----------------------------------------------------------------
//
// The grouping of double page mode is decided once per page, from the shapes of
// the pages and from which adjacent pairs are one picture. It is rebuilt from
// the scanned prefix every time the background scan advances: the prefix only
// grows, so a unit that is already final never changes again.

// spread-join: the page-facing half of the option. It covers single page mode
// as well as double page mode: a detected spread is drawn as one picture in
// both, and a step crosses the two pages it is made of. Continuous scroll is
// excluded here because it has its own pipeline.
bool Render::spreadPairingContext() const
{
    // webtoon: horizontal pairing and vertical slicing are two readings of the
    // same page, so a comic recognised as a webtoon never joins spreads, even
    // when slicing is switched off. `webtoonDetected` is the classification and
    // is decided for every book, whatever the slicing switch says. The comparison
    // panes and the page-mark mode also keep a spread off the page.
    return spreadJoinAllowed && !continuousMode && !webtoonDetected;
}

bool Render::spreadAutomaticJoinActive() const
{
    return spreadPairingContext() && spreadJoinEnabled && !spreadJoinSuspended;
}

bool Render::hasManualSpreadJoin() const
{
    for (auto it = spreadOverrides.constBegin(); it != spreadOverrides.constEnd(); ++it) {
        if (it.value().continuous) {
            return true;
        }
    }
    return false;
}

// The automatic switch gates the scan's verdicts only. A pair the reader joined
// by hand is their own and stays on the page while the switch is off.
bool Render::spreadJoinActive() const
{
    return spreadAutomaticJoinActive() || (spreadPairingContext() && hasManualSpreadJoin());
}

// The scan belongs to the automatic switch of the reading mode on screen. The
// two modes share the stored measurement, but a mode whose join is off never
// asks for the scan on its own just because the other mode's switch is on.
bool Render::spreadAutomaticScanRequested() const
{
    const bool modeSwitch = continuousMode ? spreadJoinContinuousEnabled : spreadJoinEnabled;
    return spreadJoinAllowed && modeSwitch && !spreadJoinSuspended;
}

// The scan feeds both switches: continuous scroll reads the same analysis, it
// only draws it through ContinuousPageProvider.
bool Render::spreadScanActive() const
{
    // webtoon: the kind of the comic is decided for every book, cheaply, and a
    // webtoon never joins spreads. Until the decision is in, scanning would only
    // read pages whose answer will be thrown away.
    if (!webtoonDetectionDone || webtoonDetected || spreadScanAborted) {
        return false;
    }
    // A stored scan that already reaches the last page has nothing left to do:
    // the reader must not see a progress row for a book that was measured once.
    const int pageCount = totalSourcePages();
    if (pageCount > 0 && spreadScannedThrough + 1 >= pageCount) {
        return false;
    }
    return spreadAutomaticScanRequested();
}

bool Render::currentPairIsJoinedSpread() const
{
    return pageStartsJoinedSpread(currentIndex);
}

bool Render::pageStartsJoinedSpread(int page) const
{
    if (!spreadPairingContext()) {
        return false;
    }
    // page-edit: a preview that drops one half of a spread cannot compose the
    // pair; the kept half is shown on its own.
    if ((!visiblePages.isEmpty() && !pageVisible(page)) || (!visiblePages.isEmpty() && !pageVisible(page + 1))) {
        return false;
    }
    if (const auto it = spreadOverrides.constFind(page); it != spreadOverrides.constEnd()) {
        return it.value().continuous;
    }
    if (!spreadAutomaticJoinActive()) {
        return false;
    }
    return page >= 0 && page < spreadAnalyses.size() && spreadAnalyses.at(page).continuous;
}

bool Render::pageEndsJoinedSpread(int page) const
{
    if (!spreadPairingContext()) {
        return false;
    }
    if ((!visiblePages.isEmpty() && !pageVisible(page)) || (!visiblePages.isEmpty() && !pageVisible(page - 1))) {
        return false;
    }
    const int pair = page - 1;
    if (const auto it = spreadOverrides.constFind(pair); it != spreadOverrides.constEnd()) {
        return it.value().continuous;
    }
    if (!spreadAutomaticJoinActive()) {
        return false;
    }
    return pair >= 0 && pair < spreadAnalyses.size() && spreadAnalyses.at(pair).continuous;
}

bool Render::hasSpreadOverride(int pair) const
{
    return spreadOverrides.contains(pair);
}

QVector<SpreadJoin::SpreadAnalysis> Render::effectiveSpreadAnalysisList() const
{
    const int pairCount = qMax(0, totalSourcePages() - 1);
    QVector<SpreadJoin::SpreadAnalysis> effective(pairCount);
    if (!spreadJoinAllowed || webtoonDetected) {
        return effective;
    }
    if (spreadJoinContinuousEnabled) {
        for (int pair = 0; pair < pairCount && pair < spreadAnalyses.size(); ++pair) {
            effective[pair] = spreadAnalyses.at(pair);
        }
    }
    for (auto it = spreadOverrides.constBegin(); it != spreadOverrides.constEnd(); ++it) {
        const int pair = it.key();
        if (pair >= 0 && pair < effective.size()) {
            effective[pair] = it.value();
        }
    }
    return effective;
}

SpreadJoin::SpreadAnalysis Render::effectiveAnalysis(int pair) const
{
    if (const auto it = spreadOverrides.constFind(pair); it != spreadOverrides.constEnd()) {
        return it.value();
    }
    if (pair >= 0 && pair < spreadAnalyses.size()) {
        return spreadAnalyses.at(pair);
    }
    return SpreadJoin::SpreadAnalysis();
}

QVector<SpreadJoin::PairState> Render::effectiveSpreadPairs() const
{
    QVector<SpreadJoin::PairState> effective = spreadPairs;
    for (auto it = spreadOverrides.constBegin(); it != spreadOverrides.constEnd(); ++it) {
        const int pair = it.key();
        if (pair >= 0 && pair < effective.size()) {
            effective[pair] = it.value().continuous ? SpreadJoin::PairState::Spread : SpreadJoin::PairState::NotSpread;
        }
    }
    return effective;
}

void Render::loadSpreadOverrides()
{
    spreadOverrides.clear();
    if (!comicPath.isEmpty()) {
        spreadStoreKey.comicPath = comicPath;
        SpreadJoin::SpreadOverrideStore::load(spreadStoreKey, &spreadOverrides);
    }
}

bool Render::saveSpreadOverrides()
{
    if (comicPath.isEmpty())
        return true;
    spreadStoreKey.comicPath = comicPath;
    return SpreadJoin::SpreadOverrideStore::save(spreadStoreKey, spreadOverrides);
}

void Render::setSpreadStoreKey(const SpreadJoin::SpreadStoreKey &key)
{
    spreadStoreKey = key;
    spreadStoreKey.comicPath = comicPath;
}

void Render::loadStoredSpreadState()
{
    storedSpreadState = SpreadJoin::ScanState();
    hasStoredSpreadState = false;
    spreadSavedThrough = -1;
    if (comicPath.isEmpty()) {
        return;
    }

    spreadStoreKey.comicPath = comicPath;
    SpreadJoin::ScanState loaded;
    if (SpreadJoin::SpreadStateStore::load(spreadStoreKey, &loaded) && !loaded.isEmpty()) {
        storedSpreadState = loaded;
        hasStoredSpreadState = true;
    }
}

bool Render::saveSpreadScanState(bool force)
{
    // A forced save (closing, switching comic, rescanning) waits for every queued snapshot
    // before it decides anything: an earlier write must not land after this one.
    if (force) {
        spreadStatePool.waitForDone();
    }
    if (!hasStoredSpreadState || spreadScannedThrough < 0 || comicPath.isEmpty()) {
        return true;
    }
    // A long scan writes its prefix in bursts; closing the reader is forced.
    if (!force && spreadScannedThrough - spreadSavedThrough < 16) {
        return true;
    }

    storedSpreadState.scannedThrough = spreadScannedThrough;
    storedSpreadState.aborted = spreadScanAborted;
    spreadStoreKey.comicPath = comicPath;
    if (!force) {
        // The prefix write is a burst between pages; encoding the whole prefix
        // and committing it on the GUI thread made the scan pause in plain sight.
        // One worker keeps the snapshots in order and only ever touches its own
        // copy of the key and the state. The vectors are copied out explicitly:
        // a plain struct copy shares their storage, and the next page result
        // would then deep-copy the whole prefix on the GUI thread just to detach
        // from the snapshot the worker is reading.
        const SpreadJoin::SpreadStoreKey key = spreadStoreKey;
        SpreadJoin::ScanState snapshot = storedSpreadState;
        const auto copyVector = [](const auto &source) {
            using Value = typename std::decay_t<decltype(source)>::value_type;
            QVector<Value> copy(source.size());
            std::copy(source.cbegin(), source.cend(), copy.begin());
            return copy;
        };
        snapshot.shapes = copyVector(storedSpreadState.shapes);
        snapshot.pairs = copyVector(storedSpreadState.pairs);
        snapshot.analyses = copyVector(storedSpreadState.analyses);
        spreadStatePool.start(QRunnable::create([key, snapshot] {
            SpreadJoin::SpreadStateStore::save(key, snapshot);
        }));
        spreadSavedThrough = spreadScannedThrough;
        return true;
    }
    // A forced save is the one a close or a comic change waits for: the queued
    // snapshots finished above, then the newest prefix is written, so the order
    // of the writes is the order of the scan.
    if (!SpreadJoin::SpreadStateStore::save(spreadStoreKey, storedSpreadState)) {
        return false;
    }
    spreadSavedThrough = spreadScannedThrough;
    return true;
}

SpreadJoin::SpreadAnalysis Render::effectiveSpreadAnalysis(int pair) const
{
    if (const auto it = spreadOverrides.constFind(pair); it != spreadOverrides.constEnd()) {
        return it.value();
    }
    if (!spreadJoinAllowed || webtoonDetected) {
        return SpreadJoin::SpreadAnalysis();
    }
    const bool automatic = continuousMode ? spreadJoinContinuousEnabled : (spreadJoinEnabled && !spreadJoinSuspended);
    if (automatic && pair >= 0 && pair < spreadAnalyses.size()) {
        return spreadAnalyses.at(pair);
    }
    return SpreadJoin::SpreadAnalysis();
}

bool Render::isSpreadPairKnown(int pair) const
{
    return hasSpreadOverride(pair) || (pair >= 0 && pair < spreadPairs.size() && spreadPairs.at(pair) != SpreadJoin::PairState::Unknown);
}

SpreadJoin::SpreadAnalysis Render::forcedAnalysisForPair(int pair, SpreadJoin::SeamSide side) const
{
    // The fallback: join with no trims and no overlap, in the side the reader
    // picked. A pair with no usable geometry is drawn edge to edge.
    SpreadJoin::SpreadAnalysis fallback;
    fallback.continuous = true;
    fallback.seamSide = side;
    fallback.trimA = 0;
    fallback.trimB = 0;
    fallback.overlap = 0;

    if (comic == nullptr || pair < 0 || pair + 1 >= totalSourcePages()) {
        return fallback;
    }

    // spread-join: the reader asked for this join, so the geometry search runs
    // with the loosest paper-margin gates: the current sensitivity must not veto
    // the measurement.
    const SpreadJoin::DetectorParams params = SpreadJoin::detectorParamsForSensitivity(
            SpreadJoin::Sensitivity::Loose,
            qBound(0, Configuration::getConfiguration().getSpreadJoinMaxOverlap(), 50) / 100.0);

    // The scan decodes at 1024 pixels tall; doing the same here keeps the
    // page-turn hitch reasonable on a 3000x4500 scan, where a full decode is
    // tens of megabytes per page on the GUI thread.
    constexpr int kForcedAnalysisHeight = 1024;
    const auto decode = [](const QByteArray &data, QImage &image, QSize &storedSize) {
        if (data.isEmpty()) {
            return false;
        }
        QBuffer buffer;
        buffer.setData(data);
        if (!buffer.open(QIODevice::ReadOnly)) {
            return false;
        }
        QImageReader reader(&buffer);
        reader.setAutoTransform(false);
        storedSize = reader.size();
        if (storedSize.isValid() && !storedSize.isEmpty() && storedSize.height() > kForcedAnalysisHeight) {
            const int width = qMax(1, static_cast<int>(std::lround(storedSize.width() * double(kForcedAnalysisHeight) / storedSize.height())));
            reader.setScaledSize(QSize(width, kForcedAnalysisHeight));
        }
        image = reader.read();
        if (image.isNull()) {
            // Some backends ignore setScaledSize or do not answer size().
            image = QImage::fromData(data);
            if (image.isNull()) {
                return false;
            }
            if (storedSize.isEmpty()) {
                storedSize = image.size();
            }
            if (image.height() > kForcedAnalysisHeight) {
                image = image.scaledToHeight(kForcedAnalysisHeight, Qt::SmoothTransformation);
            }
        } else if (storedSize.isEmpty()) {
            storedSize = image.size();
        }
        return !image.isNull();
    };

    QImage imageA;
    QImage imageB;
    QSize storedA;
    QSize storedB;
    if (!decode(rawDataForPage(pair), imageA, storedA) || !decode(rawDataForPage(pair + 1), imageB, storedB)) {
        return fallback;
    }

    // The geometry belongs to the side the reader chose: flipping the order must
    // not reuse the trims measured on the opposite inner edges.
    const SpreadJoin::SeamCandidates candidates = SpreadJoin::analyzeSeamCandidates(imageA, imageB, storedA, storedB, params);
    const SpreadJoin::SeamCandidate &chosen = side == SpreadJoin::SeamSide::BOnLeft ? candidates.bOnLeft : candidates.aOnLeft;
    if (!chosen.measured) {
        return fallback;
    }

    SpreadJoin::SpreadAnalysis result = chosen.analysis;
    result.continuous = true;
    result.seamSide = side;
    return result;
}

int Render::currentSpreadPair() const
{
    const int count = totalSourcePages();
    if (comic == nullptr || count < 2) {
        return -1;
    }
    // Standing on the second half of a joined spread edits that spread, not
    // the pair that starts on this page. effectiveSpreadAnalysis() follows the
    // switch of the current mode, so an automatic result does not count while
    // its switch is off and a manual verdict always does.
    if (currentIndex > 0 && effectiveSpreadAnalysis(currentIndex - 1).continuous) {
        return currentIndex - 1;
    }
    if (currentIndex + 1 < count) {
        return currentIndex;
    }
    if (currentIndex > 0) {
        return currentIndex - 1;
    }
    return -1;
}

void Render::markCurrentPairNotSpread()
{
    const int pair = currentSpreadPair();
    if (pair < 0) {
        return;
    }
    // spread-join: an explicit correction wins over a manual double page offset.
    // That offset would otherwise stop the grouping from drawing while the panel
    // reported the verdict as applied.
    spreadJoinSuspended = false;

    // Again undoes the mark, so the scan decides again. The verdict is inspected
    // first: this must not drop a forced join the reader made, or pressing the
    // wrong button once would look like it did nothing.
    const auto verdict = spreadOverrides.constFind(pair);
    if (verdict != spreadOverrides.constEnd() && !verdict.value().continuous) {
        spreadOverrides.remove(pair);
    } else {
        SpreadJoin::SpreadAnalysis notSpread;
        notSpread.continuous = false;
        notSpread.seamSide = SpreadJoin::SeamSide::None;
        spreadOverrides.insert(pair, notSpread);
    }
    saveSpreadOverrides();
    rebuildSpreadUnits();
    emit spreadAnalysisChanged();
    if (comic != nullptr) {
        update();
    }
}

void Render::setCurrentPairSide(SpreadJoin::SeamSide side)
{
    if (side == SpreadJoin::SeamSide::None) {
        return;
    }
    const int pair = currentSpreadPair();
    if (pair < 0) {
        return;
    }
    // spread-join: an explicit correction wins over a manual double page offset.
    spreadJoinSuspended = false;

    const bool automatic = continuousMode ? (spreadJoinContinuousEnabled && spreadJoinAllowed && !webtoonDetected) : spreadAutomaticJoinActive();
    const SpreadJoin::SpreadAnalysis scanned = automatic ? effectiveAnalysis(pair) : SpreadJoin::SpreadAnalysis();
    const auto verdict = spreadOverrides.constFind(pair);
    const bool manual = verdict != spreadOverrides.constEnd();

    if (manual && verdict.value().continuous && verdict.value().seamSide == side) {
        // Pressing the side that is already joined by hand drops the verdict and
        // lets the scan decide again.
        spreadOverrides.remove(pair);
    } else if (!manual && scanned.continuous && scanned.seamSide == side) {
        // Already automatic in this direction: there is nothing to force.
        return;
    } else {
        spreadOverrides.insert(pair, forcedAnalysisForPair(pair, side));
    }
    saveSpreadOverrides();
    rebuildSpreadUnits();
    emit spreadAnalysisChanged();
    if (comic != nullptr) {
        update();
    }
}

bool Render::clearAllSpreadOverrides()
{
    if (spreadOverrides.isEmpty()) {
        return true;
    }
    spreadOverrides.clear();
    const bool saved = saveSpreadOverrides();
    rebuildSpreadUnits();
    emit spreadAnalysisChanged();
    if (comic != nullptr) {
        update();
    }
    return saved;
}

void Render::applySpreadScanSwitchChange(bool wasRequested)
{
    const bool requested = spreadAutomaticScanRequested();
    if (requested && !wasRequested) {
        startSpreadAnalysis();
    } else if (!requested && wasRequested) {
        resetSpreadData();
        rebuildSpreadUnits();
    } else {
        rebuildSpreadUnits();
    }
}

void Render::setSpreadJoinEnabled(bool enabled)
{
    if (spreadJoinEnabled == enabled) {
        return;
    }

    const bool wasRequested = spreadAutomaticScanRequested();
    spreadJoinEnabled = enabled;
    // Turning the feature on or off is how the reader gets out of a manual
    // double page offset, so the automatic grouping starts again.
    spreadJoinSuspended = false;
    // The paged switch only starts or stops the scan while the paged reader is
    // on screen; in continuous scroll it is the other switch's turn. The
    // reader's manual verdicts are never reset here.
    applySpreadScanSwitchChange(wasRequested);

    emit spreadAnalysisChanged();
    if (comic != nullptr) {
        update();
    }
}

void Render::setSpreadJoinContinuousEnabled(bool enabled)
{
    if (spreadJoinContinuousEnabled == enabled) {
        return;
    }

    const bool wasRequested = spreadAutomaticScanRequested();
    spreadJoinContinuousEnabled = enabled;
    // Like the paged switch, this one only starts or stops the scan when its
    // reading mode is the one on screen.
    applySpreadScanSwitchChange(wasRequested);

    emit spreadAnalysisChanged();
    if (comic != nullptr) {
        update();
    }
}

void Render::setSpreadJoinAllowed(bool allowed)
{
    if (spreadJoinAllowed == allowed) {
        return;
    }
    const bool wasRequested = spreadAutomaticScanRequested();
    spreadJoinAllowed = allowed;
    applySpreadScanSwitchChange(wasRequested);
    emit spreadAnalysisChanged();
    if (comic != nullptr) {
        update();
    }
}

void Render::refreshSpreadDetection()
{
    // The settings are read by startSpreadAnalysis(), so dropping the results
    // is enough: a stored state measured with the new thresholds is adopted, an
    // older one is measured again.
    startSpreadAnalysis();
    emit spreadAnalysisChanged();

    if (comic != nullptr) {
        update();
    }
}

void Render::rescanSpreads()
{
    // The reader asked for a new measurement: forget the automatic scan, but
    // keep the manual verdicts, which are theirs and not the scan's. Drain the
    // queued prefix snapshots before clearing the store, or an older snapshot
    // can write the forgotten prefix back afterwards.
    spreadStatePool.waitForDone();
    storedSpreadState = SpreadJoin::ScanState();
    hasStoredSpreadState = false;
    spreadStoreKey.comicPath = comicPath;
    SpreadJoin::SpreadStateStore::clear(spreadStoreKey);
    startSpreadAnalysis();
    emit spreadAnalysisChanged();

    if (comic != nullptr) {
        update();
    }
}

void Render::setContinuousMode(bool enabled)
{
    if (continuousMode == enabled) {
        return;
    }

    // The scan follows the automatic switch of the mode on screen, so a change
    // of mode can start, adopt the stored scan, or stop the working scan.
    const bool wasRequested = spreadAutomaticScanRequested();
    // The position is a page of the file in either pipeline; only the paged
    // reader may show a band of it.
    continuousMode = enabled;
    // Units are meaningless in continuous scroll and its index is driven by
    // scrolling, so the grouping is rebuilt when paged mode comes back.
    if (!continuousMode) {
        rebuildSpreadUnits();
    }
    currentSliceIndex = 0;

    const bool requested = spreadAutomaticScanRequested();
    if (requested && !wasRequested) {
        startSpreadAnalysis();
    } else if (!requested && wasRequested) {
        resetSpreadData();
        rebuildSpreadUnits();
        // The panel listens for this to fold away a progress row of the scan
        // that just stopped, and continuous layout follows the dropped pairs.
        emit spreadAnalysisChanged();
    }

    if (comic != nullptr) {
        update();
    }
}

void Render::resetSpreadData()
{
    if (spreadScanDelayTimer != nullptr) {
        spreadScanDelayTimer->stop();
    }
    spreadScanDeferred = false;
    if (spreadScanner != nullptr) {
        spreadScanner->reset();
    }

    const int pageCount = totalSourcePages();
    spreadShapes = QVector<SpreadJoin::PageShape>(pageCount);
    spreadPairs = QVector<SpreadJoin::PairState>(qMax(0, pageCount - 1), SpreadJoin::PairState::Unknown);
    spreadAnalyses = QVector<SpreadJoin::SpreadAnalysis>(qMax(0, pageCount - 1));
    spreadScannedThrough = -1;
    spreadNextScanPage = 0;
    spreadUnits.clear();
    spreadUnitOfPage = QVector<int>(pageCount, -1);
    spreadFinalThrough = -1;
    spreadJoinSuspended = false;

    // spread-join: a fresh scan starts with nothing reported and no candidate.
    spreadScanHasCandidate = false;
    spreadScanAborted = false;
    spreadRejectedRun = 0;
    spreadScanReportedPercent = -1;
    spreadScanProgressStarted = false;
    spreadSavedThrough = -1;
}

void Render::startSpreadAnalysis()
{
    // A webtoon never joins spreads, and until the kind of the book is decided
    // the grouping would only flicker. The detection-complete path calls this
    // again for a page manga.
    if (!webtoonDetectionDone || webtoonDetected) {
        return;
    }

    resetSpreadData();

    // The automatic switch of the reading mode on screen is off. The reader's
    // manual verdicts need no scan: a manual join measures its two pages when
    // the reader asks for it, and the manual grouping is rebuilt below from the
    // page sizes. The other mode's switch only asks for the scan there.
    if (!spreadAutomaticScanRequested()) {
        rebuildSpreadUnits();
        emit spreadAnalysisChanged();
        return;
    }

    const int sensitivityValue = Configuration::getConfiguration().getSpreadJoinSensitivity();
    const int maxOverlapValue = qBound(0, Configuration::getConfiguration().getSpreadJoinMaxOverlap(), 50);
    const qreal maxOverlapFraction = maxOverlapValue / 100.0;
    const SpreadJoin::Sensitivity sensitivity = SpreadJoin::sensitivityFromInt(sensitivityValue);
    spreadDetectorParams = SpreadJoin::detectorParamsForSensitivity(sensitivity, maxOverlapFraction);

    const int pageCount = totalSourcePages();
    if (hasStoredSpreadState && storedSpreadState.isValidFor(pageCount, sensitivityValue, maxOverlapValue)) {
        spreadShapes = storedSpreadState.shapes;
        spreadPairs = storedSpreadState.pairs;
        spreadAnalyses = storedSpreadState.analyses;
        spreadScannedThrough = storedSpreadState.scannedThrough;
        spreadNextScanPage = qMin(pageCount, spreadScannedThrough + 1);
        spreadScanAborted = storedSpreadState.aborted;
        spreadScanHasCandidate = false;
        for (const SpreadJoin::PageShape &shape : spreadShapes) {
            if (SpreadJoin::couldBeSpreadHalf(QSize(shape.width, shape.height), spreadDetectorParams)) {
                spreadScanHasCandidate = true;
                break;
            }
        }
        // The progress row starts again only if the scan has pages left.
        spreadScanProgressStarted = false;
        spreadScanReportedPercent = -1;
        rebuildSpreadUnits();
        emit spreadAnalysisChanged();
        if (!spreadScanAborted && spreadScannedThrough + 1 < pageCount) {
            scheduleSpreadScan(120);
        }
        return;
    }

    // Nothing usable is stored: measure the book from the first page and keep a
    // mirror of the result that grows with it, so a reset inside this session
    // can adopt it again and the prefix can be written as it arrives.
    storedSpreadState = SpreadJoin::ScanState();
    storedSpreadState.pageCount = pageCount;
    storedSpreadState.scannedThrough = -1;
    storedSpreadState.sensitivity = sensitivityValue;
    storedSpreadState.maxOverlap = maxOverlapValue;
    storedSpreadState.detectorVersion = SpreadJoin::kSpreadAnalysisVersion;
    storedSpreadState.shapes = QVector<SpreadJoin::PageShape>(pageCount);
    storedSpreadState.pairs = QVector<SpreadJoin::PairState>(qMax(0, pageCount - 1), SpreadJoin::PairState::Unknown);
    storedSpreadState.analyses = QVector<SpreadJoin::SpreadAnalysis>(qMax(0, pageCount - 1));
    hasStoredSpreadState = true;
    scheduleSpreadScan(120);
}

bool Render::anyPageRenderRunning() const
{
    for (const PageRender *pageRender : pageRenders) {
        if (pageRender != nullptr && pageRender->isRunning()) {
            return true;
        }
    }
    return false;
}

void Render::scheduleSpreadScan(int delayMs)
{
    if (spreadScanDelayTimer == nullptr) {
        return;
    }
    spreadScanDeferred = true;
    spreadScanDelayTimer->start(delayMs);
}

void Render::requestSpreadScan()
{
    if (spreadScanDeferred) {
        return;
    }
    if (!spreadScanActive() || !hasLoadedComic() || pagesReady.isEmpty()) {
        return;
    }
    // The page on screen (and the next pages it prefetches) keep the CPU and the
    // archive first; the scan comes back as soon as no page render is running.
    if (anyPageRenderRunning()) {
        scheduleSpreadScan(40);
        return;
    }

    if (spreadScanner == nullptr) {
        spreadScanner = new SpreadScanner(this);
        connect(spreadScanner, &SpreadScanner::pageScanned, this, &Render::onPageScanned);
    }

    // The sensitivity picks the paper-margin gates; the overlap slider stays
    // the reader's own. 0 means the overlap model is off; the paper-margin
    // criterion still runs.
    const qreal maxOverlapFraction = qBound(0, Configuration::getConfiguration().getSpreadJoinMaxOverlap(), 50) / 100.0;
    const SpreadJoin::Sensitivity sensitivity = SpreadJoin::sensitivityFromInt(Configuration::getConfiguration().getSpreadJoinSensitivity());
    const SpreadJoin::DetectorParams params = SpreadJoin::detectorParamsForSensitivity(sensitivity, maxOverlapFraction);
    spreadDetectorParams = params;
    spreadScanner->setParams(params);

    // Only a few pages are queued at a time. The scan runs at low priority and
    // reads raw pages, so a 700-page book would otherwise fill the pool with
    // every page that happens to be ready and keep it busy for minutes.
    constexpr int kMaxScanJobsInFlight = 8;
    const int pageCount = totalSourcePages();
    QVector<QByteArray> *rawPages = comic->getRawData();
    while (spreadNextScanPage < pageCount && spreadNextScanPage < pagesReady.size() && pagesReady.at(spreadNextScanPage) &&
           spreadNextScanPage - (spreadScannedThrough + 1) < kMaxScanJobsInFlight) {
        const QByteArray pageData = rawPages->at(spreadNextScanPage);
        if (pageData.isEmpty()) {
            break;
        }
        const QByteArray previousData = spreadNextScanPage > 0 ? rawPages->at(spreadNextScanPage - 1) : QByteArray();
        spreadScanner->enqueue(spreadNextScanPage, pageData, previousData);
        ++spreadNextScanPage;
    }
}

void Render::onPageScanned(int page, const SpreadJoin::PageShape &shape, bool hasPair,
                           const SpreadJoin::SpreadAnalysis &analysis)
{
    if (page < 0 || page >= spreadShapes.size()) {
        return;
    }
    if (!spreadAutomaticScanRequested()) {
        return;
    }

    const bool joinedBefore = pageStartsJoinedSpread(currentIndex);
    const bool endsBefore = pageEndsJoinedSpread(currentIndex);

    spreadShapes[page] = shape;
    if (hasPair && page > 0 && page - 1 < spreadPairs.size()) {
        spreadPairs[page - 1] = analysis.continuous ? SpreadJoin::PairState::Spread
                                                    : SpreadJoin::PairState::NotSpread;
        // Keep the diagnostics of the pair too: the trims are needed when drawing.
        spreadAnalyses[page - 1] = analysis;
    }
    spreadScannedThrough = qMax(spreadScannedThrough, page);

    // The stored copy grows with the working one, so a reset inside this session
    // can adopt the same prefix and the scan can be written in bursts.
    if (hasStoredSpreadState && storedSpreadState.shapes.size() == spreadShapes.size()) {
        storedSpreadState.shapes[page] = shape;
        if (hasPair && page > 0 && page - 1 < storedSpreadState.pairs.size()) {
            storedSpreadState.pairs[page - 1] = spreadPairs.at(page - 1);
            storedSpreadState.analyses[page - 1] = analysis;
        }
        storedSpreadState.scannedThrough = spreadScannedThrough;
    }

    // spread-join: a page that could be half of a spread is what makes the
    // progress worth reporting. A run of pages that cannot be (a webtoon, a book
    // of landscape pages) means there is nothing to find: give up instead of
    // decoding the rest of the file.
    const QSize shapeSize(shape.width, shape.height);
    const bool candidate = SpreadJoin::couldBeSpreadHalf(shapeSize, spreadDetectorParams);
    if (candidate) {
        spreadScanHasCandidate = true;
        spreadRejectedRun = 0;
    } else if (!spreadScanHasCandidate) {
        ++spreadRejectedRun;
        if (spreadRejectedRun >= 16) {
            abortSpreadScan();
            return;
        }
    }

    // Rebuilding the whole unit table and redrawing the continuous layout on
    // every decoded page is O(n²) on a long book. The page on screen and the
    // last page always have to be exact; the rest can wait a few pages.
    const bool lastPage = spreadScannedThrough + 1 >= totalSourcePages();
    const bool nearView = page <= currentIndex + 4;
    const bool periodic = (page % 8) == 0;
    const bool unitsChanged = lastPage || nearView || periodic;
    if (unitsChanged) {
        rebuildSpreadUnits();
    }

    // A page that was not ready when the scan was asked for may be now.
    requestSpreadScan();

    // The end of the scan is the moment the state is complete; every few pages
    // in between writes a prefix, so closing the reader does not lose the run.
    saveSpreadScanState(lastPage);

    // No progress before a candidate: a webtoon used to sit on "Finding page
    // spreads..." for the whole file without a single spread to find.
    if (spreadScanHasCandidate) {
        const int scanned = spreadScannedThrough + 1;
        const int total = qMax(1, totalSourcePages());
        const int percent = qBound(0, int(qint64(scanned) * 100 / total), 100);
        if (!spreadScanProgressStarted || scanned >= total || percent / 5 != spreadScanReportedPercent / 5) {
            spreadScanProgressStarted = true;
            spreadScanReportedPercent = percent;
            emit spreadScanProgress(scanned, total);
        }
    }

    if (unitsChanged) {
        emit spreadScanAdvanced();
    }

    // Only the pairs around the page on screen can change what is displayed. A
    // unit is final once the scan is two pages past its end, so this window is
    // wide enough to cover the last result that can move the current view.
    if (!nearView) {
        return;
    }

    // The current view may now belong to a pair, possibly one that starts a page
    // earlier (the second half of a saved spread, for instance).
    if (spreadJoinActive()) {
        if (doublePage) {
            if (const QVector<int> *unit = unitForPage(currentIndex)) {
                if (unit->size() == 2 && unit->first() != currentIndex) {
                    // goTo() also emits pageChanged and redraws.
                    goTo(unit->first());
                    emit spreadAnalysisChanged();
                    return;
                }
            }
            update();
        } else if (pageEndsJoinedSpread(currentIndex)) {
            // Single page mode: the page opened from a bookmark or from the last
            // session can be the second half of a pair discovered just now.
            goTo(currentIndex);
            emit spreadAnalysisChanged();
            return;
        } else if (pageStartsJoinedSpread(currentIndex) != joinedBefore ||
                   pageEndsJoinedSpread(currentIndex) != endsBefore) {
            // Only a changed verdict for the page on screen changes the picture:
            // the scan measuring the pages around it is not a reason to repaint
            // the page the reader is looking at.
            update();
        }
    }

    emit spreadAnalysisChanged();
}

void Render::abortSpreadScan()
{
    spreadScanAborted = true;
    spreadScanDeferred = false;
    if (spreadScanDelayTimer != nullptr) {
        spreadScanDelayTimer->stop();
    }
    if (hasStoredSpreadState) {
        storedSpreadState.aborted = true;
    }
    if (spreadScanner != nullptr) {
        // Drop whatever has not started; the pages already measured stay valid.
        spreadScanner->reset();
    }
    // The "nothing to find here" answer is worth keeping too: without it every
    // open would decode the first pages of a landscape book again.
    saveSpreadScanState(true);
}

void Render::rebuildSpreadUnits()
{
    spreadUnits.clear();
    spreadUnitOfPage.fill(-1, spreadShapes.size());
    spreadFinalThrough = -1;

    const int pageCount = spreadShapes.size();
    if (!spreadJoinActive() || pageCount == 0) {
        return;
    }

    spreadCoverAlone = Configuration::getConfiguration().getSettings()->value(COVER_IS_SP, true).toBool();

    // Only the reader's manual verdicts draw here (automatic joining is off or
    // the double-page offset suspended it). There is no scanned prefix to wait
    // for: the grouping uses the page sizes the loader has already read, so the
    // reader's usual portrait pairing stays exactly what it was without a scan.
    if (!spreadAutomaticJoinActive()) {
        QVector<SpreadJoin::PageShape> pages(pageCount);
        for (int page = 0; page < pageCount; ++page) {
            if (page < failedPages.size() && failedPages.at(page)) {
                pages[page].width = 1;
                pages[page].height = 2;
                pages[page].known = true;
            } else if (page < pageSizes.size() && pageSizes.at(page).isValid() && !pageSizes.at(page).isEmpty()) {
                pages[page].width = pageSizes.at(page).width();
                pages[page].height = pageSizes.at(page).height();
                pages[page].known = true;
            }
        }
        QVector<SpreadJoin::PairState> pairs(qMax(0, pageCount - 1), SpreadJoin::PairState::Unknown);
        QVector<int> forcedPairs;
        for (auto it = spreadOverrides.constBegin(); it != spreadOverrides.constEnd(); ++it) {
            const int pair = it.key();
            if (pair < 0 || pair >= pairs.size()) {
                continue;
            }
            pairs[pair] = it.value().continuous ? SpreadJoin::PairState::Spread : SpreadJoin::PairState::NotSpread;
            if (it.value().continuous) {
                forcedPairs.append(pair);
            }
        }
        spreadUnits = SpreadJoin::buildUnits(pages, pairs, spreadCoverAlone, forcedPairs);
        for (int unitIndex = 0; unitIndex < spreadUnits.size(); ++unitIndex) {
            const QVector<int> &unit = spreadUnits.at(unitIndex);
            for (int page : unit) {
                if (page >= 0 && page < spreadUnitOfPage.size()) {
                    spreadUnitOfPage[page] = unitIndex;
                }
            }
        }
        spreadFinalThrough = pageCount - 1;
        return;
    }

    // spread-join: a pair the reader joined by hand has to work before the
    // background scan reaches it, and it has to work on pages the scan would
    // never pair (landscape pages). The prefix is extended to cover those pairs
    // and they are passed to buildUnits(), which skips the portrait rule for
    // them. The pages between the scan and a forced pair are still unknown, so
    // they stand alone until the scan reaches them; the next result rebuilds.
    int through = spreadScannedThrough;
    QVector<int> forcedPairs;
    for (auto it = spreadOverrides.constBegin(); it != spreadOverrides.constEnd(); ++it) {
        if (it.value().continuous) {
            through = qMax(through, it.key() + 1);
            forcedPairs.append(it.key());
        }
    }
    if (through < 0) {
        return;
    }

    const int prefix = qMin(through + 1, pageCount);
    const int pairCount = qMax(0, qMin(prefix - 1, spreadPairs.size()));
    forcedPairs.erase(std::remove_if(forcedPairs.begin(), forcedPairs.end(),
                                     [pairCount](int pair) { return pair < 0 || pair >= pairCount; }),
                      forcedPairs.end());
    spreadCoverAlone = Configuration::getConfiguration().getSettings()->value(COVER_IS_SP, true).toBool();

    spreadUnits = SpreadJoin::buildUnits(spreadShapes.mid(0, prefix), effectiveSpreadPairs().mid(0, pairCount),
                                         spreadCoverAlone, forcedPairs);

    for (int unitIndex = 0; unitIndex < spreadUnits.size(); ++unitIndex) {
        const QVector<int> &unit = spreadUnits.at(unitIndex);
        for (int page : unit) {
            if (page >= 0 && page < spreadUnitOfPage.size()) {
                spreadUnitOfPage[page] = unitIndex;
            }
        }
    }

    // A unit is final once the scan is two pages past its end: deciding the unit
    // before it takes one page of lookahead, and deciding where the next one
    // starts can influence it as well. The tail is redone on the next result.
    if (spreadScannedThrough >= pageCount - 1) {
        spreadFinalThrough = pageCount - 1;
    } else {
        for (const QVector<int> &unit : std::as_const(spreadUnits)) {
            if (unit.last() + 2 <= spreadScannedThrough) {
                spreadFinalThrough = unit.last();
            } else {
                break;
            }
        }
    }
}

void Render::ensureSpreadUnitsCurrent()
{
    const bool coverAlone = Configuration::getConfiguration().getSettings()->value(COVER_IS_SP, true).toBool();
    if (coverAlone != spreadCoverAlone) {
        rebuildSpreadUnits();
    }
}

const QVector<int> *Render::unitForPage(int page) const
{
    if (page < 0 || page >= spreadUnitOfPage.size()) {
        return nullptr;
    }
    const int unitIndex = spreadUnitOfPage.at(page);
    if (unitIndex < 0 || unitIndex >= spreadUnits.size()) {
        return nullptr;
    }
    const QVector<int> &unit = spreadUnits.at(unitIndex);
    if (page > spreadFinalThrough) {
        // spread-join: a pair the reader joined by hand is usable the moment it
        // is made, even before the background scan has reached it. Its unit is
        // marked by the override on its first page.
        const bool forced = unit.size() == 2 && spreadOverrides.contains(unit.first()) && spreadOverrides.value(unit.first()).continuous;
        if (!forced) {
            return nullptr;
        }
    }
    return &unit;
}

int Render::snapToUnitStart(int page) const
{
    if (!spreadJoinActive()) {
        return page;
    }

    if (doublePage) {
        if (const QVector<int> *unit = unitForPage(page)) {
            return unit->first();
        }
        return page;
    }

    // Single page mode has no pairing rule of its own: only a spread the pixels
    // proved is a unit, so only its second half has to be pulled back.
    if (pageEndsJoinedSpread(page)) {
        return page - 1;
    }
    return page;
}

void Render::setComic(Comic *c)
{
    if (comic != nullptr) {
        comic->moveToThread(QApplication::instance()->thread());
        comic->disconnect();
        comic->deleteLater();
    }
    comic = c;
}

void Render::prepareAvailablePage(int page)
{
    // A page thread can outlive the comic it was rendering: leaving a comparison releases the
    // right pane while a page is still finishing. Its pageReady arrives on the GUI thread
    // afterwards, and must not touch a comic that is already gone.
    if (comic == nullptr) {
        return;
    }

    emit pageRendered(page);

    const int bufferIndex = currentPageBufferedIndex + (page - currentIndex);
    if (page >= 0 && page < pageSizes.size() && !pageSizes[page].isValid() && !failedPages[page] &&
        bufferIndex >= 0 && bufferIndex < buffer.size() && !buffer[bufferIndex]->isNull()) {
        // the header of this image did not give its size, the decoded image does (it is already rotated)
        QSize size = buffer[bufferIndex]->size();
        if (imageRotation == 90 || imageRotation == 270) {
            size.transpose();
        }
        const auto viewBefore = currentDoublePageView();
        pageSizes[page] = size;
        updatePageShape(page);
        refreshDoublePageView(viewBefore);
    }

    // webtoon: a slice is one page whatever the page mode says, so the
    // single-page readiness rule applies even when double page mode is on.
    if (!doublePage || isWebtoonActive()) {
        if (currentIndex != page) {
            // spread-join: the second half completes the view of a joined spread.
            if (spreadJoinActive() && page == currentIndex + 1 && pageStartsJoinedSpread(currentIndex)) {
                emit currentPageReady();
            }
            return;
        }
        // webtoon: a finished worker whose buffer is still empty did not decode
        // the slice. Remember it, so an update does not start the same work again
        // and the page can settle on "Page not available!" (W89, 0043).
        if (isWebtoonActive()) {
            const PageRender *finished = pageRenders.at(currentPageBufferedIndex);
            if (finished != nullptr && !finished->isRunning() && buffer[currentPageBufferedIndex]->isNull()) {
                webtoonFailedSlices.insert(webtoonSliceKey(page, finished->getSlice()));
            }
        }
        // webtoon: a turn can arrive while this band is being rendered. The
        // picture that just finished is then not the band on screen, and
        // announcing it would leave the reader on a slice the renderer already
        // left behind. Build the band the reader is on and announce only that.
        const PageRender *pageRender = pageRenders.at(currentPageBufferedIndex);
        if (isWebtoonActive() && pageRender != nullptr && pageRender->getSlice() != currentSliceIndex) {
            QTimer::singleShot(0, this, [this] { update(); });
            return;
        }
        // spread-join: wait for the second half before drawing a spread as one
        // picture, otherwise the first half would flash on its own.
        if (spreadJoinActive() && pageStartsJoinedSpread(currentIndex) && currentIndex + 1 < (int)comic->numPages() && buffer[currentPageBufferedIndex + 1]->isNull()) {
            return;
        }
        emit currentPageReady();
        return;
    }

    if (currentDoublePageView().contains(page)) {
        showDoublePageViewIfRendered(page);
    }
}

// the view is shown when all its pages are rendered, `renderedPage` is the page that has just been rendered (if any)
void Render::showDoublePageViewIfRendered(int renderedPage)
{
    const auto view = currentDoublePageView();
    for (int viewPage = view.first; viewPage <= view.last; ++viewPage) {
        const int index = currentPageBufferedIndex + (viewPage - currentIndex);
        // a page that cannot be rendered does not stop the rest of its view
        if (viewPage != renderedPage && buffer[index]->isNull() && !pageCannotBeRendered(viewPage)) {
            return;
        }
    }

    doublePageNavigator.viewDisplayed(view);
    emit currentPageReady();
}

// a failed page is never rendered, so its view is shown when the failure is known
void Render::showDoublePageViewWithFailedPages()
{
    if (!doublePage || !doublePageLayoutIsReady()) {
        return;
    }

    const auto view = currentDoublePageView();
    for (int viewPage = view.first; viewPage <= view.last; ++viewPage) {
        if (viewPage < failedPages.size() && failedPages[viewPage]) {
            showDoublePageViewIfRendered();
            return;
        }
    }
}

void Render::update()
{
    render();
}
//-----------------------------------------------------------------------------
// Comic interface
//-----------------------------------------------------------------------------
void Render::load(const QString &path, int atPage)
{
    createComic(path);
    if (comic != nullptr) {
        loadComic(path, atPage);
        startLoad();
    }
}

//-----------------------------------------------------------------------------
void Render::load(const QString &path, const ComicDB &comicDB)
{
    // TODO prepare filters
    for (int i = 0; i < filters.count(); i++) {
        auto *filter = filters.at(i);
        if (typeid(*filter) == typeid(BrightnessFilter)) {
            if (comicDB.info.brightness == -1)
                filter->setLevel(0);
            else
                filter->setLevel(comicDB.info.brightness);
        }
        if (typeid(*filter) == typeid(ContrastFilter)) {
            if (comicDB.info.contrast == -1)
                filter->setLevel(100);
            else
                filter->setLevel(comicDB.info.contrast);
        }
        if (typeid(*filter) == typeid(GammaFilter)) {
            if (comicDB.info.gamma == -1)
                filter->setLevel(100);
            else
                filter->setLevel(comicDB.info.gamma);
        }
    }
    createComic(path);
    if (comic != nullptr) {
        loadComic(path, comicDB);
        startLoad();
    }
}

void Render::createComic(const QString &path)
{
    // Stop the page threads of the comic that is being replaced and flush what they still
    // posted. A pageReady that is delivered after the comic below is deleted would call
    // numPages() on a dead Comic; reloading a pane twice in a row (a comparison swap
    // followed by leaving it, or a comic change) is enough to hit it.
    invalidate();

    comicPath = path;
    spreadStoreKey.comicPath = path;
    previousIndex = currentIndex = 0;
    resetDoublePageNavigation();
    pagesEmited.clear();
    webtoonArchiveSolidValue = ArchiveSolid::Unknown;
    webtoonPositionRestorable = false;
    webtoonPositionReady = false;
    resetWebtoonData();
    resetSpreadData();
    loadSpreadOverrides();
    loadStoredSpreadState();

    if (comic != nullptr) {
        comic->invalidate();
        comic->disconnect();
        // Dispatch pending events to guard against race conditons
        QCoreApplication::sendPostedEvents(this);
        comic->deleteLater();
    }
    comic = FactoryComic::newComic(path);

    if (comic == nullptr) // archivo no encontrado o no válido
    {
        emit errorOpening();
        reset();
        return;
    }

    connect(comic, QOverload<>::of(&Comic::errorOpening), this, QOverload<>::of(&Render::errorOpening), Qt::QueuedConnection);
    connect(comic, QOverload<QString>::of(&Comic::errorOpening), this, QOverload<QString>::of(&Render::errorOpening), Qt::QueuedConnection);
    connect(comic, &Comic::crcErrorFound, this, &Render::crcError, Qt::QueuedConnection);
    connect(comic, QOverload<>::of(&Comic::errorOpening), this, &Render::reset, Qt::QueuedConnection);
    connect(comic, QOverload<int>::of(&Comic::imageLoaded), this, &Render::pageRawDataReady, Qt::QueuedConnection);
    connect(comic, &Comic::pageFailed, this, &Render::pageFailed, Qt::QueuedConnection);
    connect(comic, &Comic::imagesLoaded, this, &Render::allPagesProcessed, Qt::QueuedConnection);
    connect(comic, QOverload<int>::of(&Comic::imageLoaded), this, QOverload<int>::of(&Render::imageLoaded), Qt::QueuedConnection);
    connect(comic, &Comic::openAt, this, &Render::renderAt, Qt::QueuedConnection);
    connect(comic, QOverload<unsigned int>::of(&Comic::numPages), this, QOverload<unsigned int>::of(&Render::numPages), Qt::QueuedConnection);
    connect(comic, QOverload<unsigned int>::of(&Comic::numPages), this, QOverload<unsigned int>::of(&Render::setNumPages), Qt::QueuedConnection);
    connect(comic, QOverload<int, const QByteArray &>::of(&Comic::imageLoaded), this, QOverload<int, const QByteArray &>::of(&Render::imageLoaded), Qt::QueuedConnection);
    connect(comic, &Comic::isBookmark, this, &Render::currentPageIsBookmark, Qt::QueuedConnection);
    connect(
            comic, &Comic::archiveSolidKnown, this,
            [this](bool solid) {
                webtoonArchiveSolidValue = solid ? ArchiveSolid::Solid : ArchiveSolid::NotSolid;
                emit webtoonProgressChanged();
            },
            Qt::QueuedConnection);

    connect(comic, &Comic::bookmarksUpdated, this, &Render::bookmarksUpdated, Qt::QueuedConnection);

    // W89, 0043: the end of the sequential load is an event. A page the loader
    // never produced is no longer "on its way", so the view can say so instead of
    // waiting.
    webtoonSourceLoadingFinished = false;
    connect(
            comic, &Comic::imagesLoaded, this,
            [this] {
                webtoonSourceLoadingFinished = true;
                if (isWebtoonActive()) {
                    // The sweep consumes pages as they arrive, but the last page
                    // can arrive after the last sweep event: this kick is what
                    // asks for it. Without it a book whose last page arrived late
                    // sits at the counters it had until the reader turns a page.
                    kickWebtoonSweep();
                    // Re-evaluate the page on screen: a page the loader did not
                    // produce now has its terminal state (W89, 0043).
                    update();
                }
                // The stage of the panel changes with this flag even when the
                // sweep has nothing to queue (a paused or already measured
                // book); without the signal the line stays on "Reading the
                // file" until the reader turns a page (H37).
                emit webtoonProgressChanged();
            },
            Qt::QueuedConnection);

    // connect(comic,SIGNAL(isLast()),this,SIGNAL(isLast()));
    // connect(comic,SIGNAL(isCover()),this,SIGNAL(isCover()));

    pagesReady.clear();
}
void Render::loadComic(const QString &path, const ComicDB &comicDB)
{
    comic->load(path, comicDB);
}
void Render::loadComic(const QString &path, int atPage)
{
    comic->load(path, atPage);
}

void Render::startLoad()
{
    QThread *thread = nullptr;

    thread = new QThread();

    comic->moveToThread(thread);

    connect(comic, QOverload<>::of(&Comic::errorOpening), thread, &QThread::quit, Qt::QueuedConnection);
    connect(comic, QOverload<QString>::of(&Comic::errorOpening), thread, &QThread::quit, Qt::QueuedConnection);
    connect(comic, &Comic::imagesLoaded, thread, &QThread::quit, Qt::QueuedConnection);
    connect(comic, &Comic::destroyed, thread, &QThread::quit, Qt::QueuedConnection);
    connect(comic, &Comic::invalidated, thread, &QThread::quit, Qt::QueuedConnection);
    connect(thread, &QThread::started, comic, &Comic::process);
    connect(thread, &QThread::finished, thread, &QObject::deleteLater);

    if (thread != nullptr)
        thread->start();

    // The loader starts from zero: the panel says how much of the file is in.
    webtoonPagesDeliveredValue = 0;
    webtoonLoadProgressEmittedAt = 0;

    invalidate();
    loadedComic = true;
    update();
}

void Render::renderAt(int page)
{
    // page-edit: the preview rule skips the pages it drops, so an explicit
    // position lands on the next kept page instead of a page the reader is not
    // supposed to see.
    if (!visiblePages.isEmpty()) {
        const int visible = snapToVisiblePage(page, 1);
        if (visible >= 0) {
            page = visible;
        }
    }
    // spread-join: opening at the second half of a spread lands on the first one.
    // The scan has not run yet, so this only matters when it is called again.
    page = snapToUnitStart(page);
    previousIndex = currentIndex = page;
    // webtoon: opening on a page inside a run shows the band that holds the top
    // of that page, so the reader lands where the bookmark says.
    currentSliceIndex = isWebtoonActive() ? webtoonSliceCoveringPage(page) : 0;
    webtoonPositionReady = true;
    applyPendingWebtoonPosition();
    resetDoublePageNavigation();
    sampleWebtoonJoins();
    sampleWebtoonContent();
    emit pageChanged(page);
}

void Render::reset()
{
    loadedComic = false;
    invalidate();
}
// si se solicita la siguiente página, se calcula cuál debe ser en función de si se lee en modo a doble página o no.
// la página sólo se renderiza, si realmente ha cambiado.
void Render::nextPage()
{
    clearPendingWebtoonPosition();
    // spread-join: in single page mode a detected spread is one view, so the step
    // has to cross both of its pages. Every other page keeps the reader's own
    // one-page step.
    if (!doublePage && spreadJoinActive()) {
        const int target = snapToVisiblePage(nextSinglePageViewIndex(), 1);
        if (target >= 0 && target != currentIndex) {
            comic->setIndex(target);
            previousIndex = currentIndex;
            currentIndex = target;
            update();
            emit pageChanged(currentIndex);
        } else {
            emit isLast();
        }
        return;
    }

    // webtoon: a slice is one step, whichever page mode is selected. Double page
    // mode would pair two unrelated bands.
    if (isWebtoonActive()) {
        if (isWebtoonProvisionalView()) {
            if (currentSliceIndex + 1 < currentSliceCount()) {
                ++currentSliceIndex;
                update();
                emit pageChanged(currentIndex);
            } else {
                const QVector<Webtoon::Slice> shown = displaySliceBandsOf(currentIndex, currentSliceIndex);
                const int nextPage = (shown.isEmpty() ? currentIndex : int(shown.last().sourcePage)) + 1;
                if (nextPage < totalSourcePages()) {
                    comic->setIndex(nextPage);
                    previousIndex = currentIndex;
                    currentIndex = nextPage;
                    currentSliceIndex = 0;
                    focusWebtoonPage(nextPage);
                    sampleWebtoonJoins();
                    sampleWebtoonContent();
                    update();
                    emit pageChanged(currentIndex);
                } else {
                    emit isLast();
                }
            }
            return;
        }
        if (currentSliceIndex + 1 < currentSliceCount()) {
            ++currentSliceIndex;
            update();
            emit pageChanged(currentIndex);
        } else {
            // The rest of the run is on screen already: the next view starts on
            // the page after its last one.
            const int nextPage = webtoonRunLast.value(currentIndex, currentIndex) + 1;
            if (nextPage < totalSourcePages()) {
                comic->setIndex(nextPage);
                previousIndex = currentIndex;
                currentIndex = nextPage;
                currentSliceIndex = 0;
                // The scan may not have cut that page yet. It stays whole until its
                // window is measured; all the reader can do is ask for it first.
                focusWebtoonPage(nextPage);
                sampleWebtoonJoins();
                sampleWebtoonContent();
                update();
                emit pageChanged(currentIndex);
            } else {
                emit isLast();
            }
        }
        return;
    }

    if (doublePage) {
        nextDoublePageView();
        return;
    }

    const int nextPage = snapToVisiblePage(comic->nextPage(), 1);
    if (nextPage < 0) {
        emit isLast();
        return;
    }
    // se fuerza renderizado si la página ha cambiado
    if (currentIndex != nextPage) {
        previousIndex = currentIndex;
        currentIndex = nextPage;
        update();
        emit pageChanged(currentIndex);
    } else if (hasLoadedComic() && ((unsigned int)currentIndex == numPages() - 1)) {
        emit isLast();
    }
}

// si se solicita la página anterior, se calcula cuál debe ser en función de si se lee en modo a doble página o no.
// la página sólo se renderiza, si realmente ha cambiado.
void Render::previousPage()
{
    clearPendingWebtoonPosition();
    // spread-join: coming back over a joined spread steps over both halves.
    if (!doublePage && spreadJoinActive()) {
        const int target = snapToVisiblePage(previousSinglePageViewIndex(), -1);
        if (target >= 0 && target != currentIndex) {
            comic->setIndex(target);
            previousIndex = currentIndex;
            currentIndex = target;
            update();
            emit pageChanged(currentIndex);
        } else {
            emit isCover();
        }
        return;
    }

    // webtoon: one slice, one step.
    if (isWebtoonActive()) {
        if (isWebtoonProvisionalView()) {
            if (currentSliceIndex > 0) {
                --currentSliceIndex;
                update();
                emit pageChanged(currentIndex);
            } else {
                const int previous = currentIndex - 1;
                if (previous >= 0) {
                    comic->setIndex(previous);
                    previousIndex = currentIndex;
                    currentIndex = previous;
                    currentSliceIndex = 0;
                    focusWebtoonPage(previous);
                    sampleWebtoonJoins();
                    sampleWebtoonContent();
                    update();
                    emit pageChanged(currentIndex);
                } else {
                    emit isCover();
                }
            }
            return;
        }
        if (currentSliceIndex > 0) {
            --currentSliceIndex;
            update();
            emit pageChanged(currentIndex);
        } else {
            // Going back from the start of a run lands on the last view of the
            // page before it.
            const int previous = webtoonRunStart(currentIndex) - 1;
            if (previous >= 0) {
                comic->setIndex(previous);
                previousIndex = currentIndex;
                currentIndex = previous;
                currentSliceIndex = qMax(0, sliceCountOf(previous) - 1);
                sampleWebtoonJoins();
                sampleWebtoonContent();
                update();
                emit pageChanged(currentIndex);
            } else {
                emit isCover();
            }
        }
        return;
    }

    if (doublePage) {
        previousDoublePageView();
        return;
    }

    const int previousPage = snapToVisiblePage(comic->previousPage(), -1);
    if (previousPage < 0) {
        emit isCover();
        return;
    }

    // se fuerza renderizado si la página ha cambiado
    if (currentIndex != previousPage) {
        previousIndex = currentIndex;
        currentIndex = previousPage;
        update();
        emit pageChanged(currentIndex);
    } else if (hasLoadedComic() && (currentIndex == 0)) {
        emit isCover();
    }
}

// spread-join: where a single page step lands. A joined spread is one view, so
// stepping over it crosses both halves; at the end of the comic the step stays
// put, it must never stop on the hidden second half.
int Render::nextSinglePageViewIndex()
{
    const int last = static_cast<int>(numPages()) - 1;
    if (currentPairIsJoinedSpread()) {
        return currentIndex + 2 <= last ? currentIndex + 2 : currentIndex;
    }
    return currentIndex < last ? currentIndex + 1 : currentIndex;
}

int Render::previousSinglePageViewIndex()
{
    // spread-join: the current page is the *start* of the view, so what decides
    // the step is the page just before it. Checking the current page instead
    // landed on the second half of the previous pair, which is not a view: the
    // reader saw a single page, and the next step skipped the whole spread.
    if (currentIndex > 0 && pageEndsJoinedSpread(currentIndex - 1)) {
        return qMax(0, currentIndex - 2);
    }
    return qMax(0, currentIndex - 1);
}

// moves the double page grouping by one page, the page becomes the anchor of a new layout
void Render::offsetDoublePage(int offset)
{
    if (!hasLoadedComic()) {
        return;
    }

    // spread-join: the manual offset only exists in double page mode.
    if (!doublePage || isWebtoonActive()) {
        return;
    }

    const int page = qBound(0, currentIndex + offset, static_cast<int>(numPages()) - 1);
    if (page != currentIndex) {
        // spread-join: the reader asked for a pairing of their own. Automatic
        // grouping steps aside until the comic is opened again, the option is
        // toggled, double page mode is left or a correction is made, otherwise
        // the next scan result would pull the view back. An offset that cannot
        // move (already on the first or last page) is not a pairing request and
        // must not suspend anything.
        spreadJoinSuspended = true;
        goTo(page);
    } else if (offset > 0) {
        emit isLast();
    } else {
        emit isCover();
    }
}

unsigned int Render::getIndex()
{
    return currentIndex;
}

unsigned int Render::numPages()
{
    // The page count of the file. Slicing is a property of the view, not of the
    // comic: the flow, the go-to dialog and the saved progress count file pages.
    return totalSourcePages();
}

void Render::setVisiblePages(const QVector<bool> &visible)
{
    if (visible.isEmpty() || visible.size() != totalSourcePages()) {
        clearVisiblePages();
        return;
    }
    visiblePages = visible;
}

void Render::clearVisiblePages()
{
    visiblePages.clear();
}

bool Render::pageVisible(int page) const
{
    if (visiblePages.isEmpty()) {
        return true;
    }
    return page >= 0 && page < visiblePages.size() && visiblePages.at(page);
}

int Render::visiblePageCount() const
{
    if (visiblePages.isEmpty()) {
        return totalSourcePages();
    }
    int count = 0;
    for (const bool visible : visiblePages) {
        if (visible) {
            ++count;
        }
    }
    return count;
}

int Render::visiblePageNumber(int page) const
{
    if (visiblePages.isEmpty()) {
        return page >= 0 && page < totalSourcePages() ? page : -1;
    }
    if (!pageVisible(page)) {
        return -1;
    }
    int number = 0;
    for (int index = 0; index < page; ++index) {
        if (visiblePages.at(index)) {
            ++number;
        }
    }
    return number;
}

int Render::snapToVisiblePage(int page, int direction) const
{
    const int count = totalSourcePages();
    if (count <= 0) {
        return -1;
    }
    if (visiblePages.isEmpty()) {
        return qBound(0, page, count - 1);
    }

    page = qBound(0, page, count - 1);
    const int step = direction >= 0 ? 1 : -1;
    for (int candidate = page; candidate >= 0 && candidate < count; candidate += step) {
        if (visiblePages.at(candidate)) {
            return candidate;
        }
    }
    for (int candidate = page; candidate >= 0 && candidate < count; candidate -= step) {
        if (visiblePages.at(candidate)) {
            return candidate;
        }
    }
    return -1;
}

int Render::totalSourcePages() const
{
    return comic != nullptr ? static_cast<int>(comic->numPages()) : 0;
}

bool Render::isWebtoonActive() const
{
    // Continuous scroll reads the strip the way it was drawn, so slicing is a
    // paged-reader option only.
    return webtoonSlicingEnabled && webtoonDetected && !continuousMode;
}

bool Render::currentPageHoldsCurrentSlice() const
{
    if (!isWebtoonActive()) {
        return true;
    }
    if (currentPageBufferedIndex < 0 || currentPageBufferedIndex >= buffer.size()) {
        return false;
    }
    const QImage *image = buffer.at(currentPageBufferedIndex);
    if (image == nullptr || image->isNull()) {
        return false;
    }
    // A worker that is still running owns the slot: it may already have written
    // part of a band, and it is never the band of a turn that came after it.
    const PageRender *pageRender = pageRenders.at(currentPageBufferedIndex);
    if (pageRender != nullptr && pageRender->isRunning()) {
        return false;
    }
    return pageRender == nullptr || pageRender->getSlice() == currentSliceIndex;
}

bool Render::isWebtoonAnalysing() const
{
    // The classification runs for every book, whatever the slicing switch says.
    return !webtoonDetectionDone && webtoonShapesMeasured > 0;
}

bool Render::isCurrentPageWaitingForBytes() const
{
    if (!loadedComic || currentIndex < 0 || currentIndex >= pagesReady.size()) {
        return false;
    }
    if (pagesReady.at(currentIndex)) {
        return false;
    }
    if (currentIndex < failedPages.size() && failedPages.at(currentIndex)) {
        return false;
    }
    if (!isWebtoonActive()) {
        // While the loader runs, an absent page is still coming; after it, the
        // missing verdict is already settled elsewhere (W89).
        return !webtoonSourceLoadingFinished;
    }
    return !webtoonPageUnavailable(currentIndex);
}

int Render::webtoonRunStart(int sourcePage) const
{
    if (sourcePage < 0 || sourcePage >= webtoonRunFirst.size()) {
        return sourcePage;
    }
    const int run = webtoonRunFirst.at(sourcePage);
    return run >= 0 ? run : sourcePage;
}

int Render::sliceCountOf(int sourcePage) const
{
    if (!isWebtoonActive() || sourcePage < 0 || sourcePage >= webtoonSliceCounts.size()) {
        return 1;
    }
    if (webtoonProvisionalDisplayFor(sourcePage)) {
        return qMax(1, int(webtoonProvisionalSlices.size()));
    }
    // Every page of a run reads the slices of that run: the page boundaries
    // inside it are seams, not page breaks. The table is the answer: a count that
    // outran its table would promise a slice the reader cannot be shown (H40).
    const int run = webtoonRunStart(sourcePage);
    if (run < 0 || run >= webtoonRunSlices.size()) {
        return 1;
    }
    return qMax(1, int(webtoonRunSlices.at(run).size()));
}

int Render::webtoonNumberingDefects() const
{
    if (!isWebtoonActive()) {
        return 0;
    }
    int defects = 0;
    for (int page = 0; page < webtoonShapes.size(); ++page) {
        const int declared = webtoonSliceCounts.value(page, 0);
        if (webtoonRunFirst.value(page, -1) != page) {
            // A page inside a run has no count of its own: the run's page does.
            if (declared != 0) {
                ++defects;
            }
            continue;
        }
        const int held = page < webtoonRunSlices.size() ? int(webtoonRunSlices.at(page).size()) : 0;
        // An empty table is one whole page, which is what the reader is shown
        // while the run has not been cut yet.
        if (declared != qMax(1, held)) {
            ++defects;
        }
    }
    return defects;
}

QVector<Webtoon::Slice> Render::sliceBandsOf(int sourcePage, int slice) const
{
    if (!isWebtoonActive() || sourcePage < 0 || slice < 0) {
        return QVector<Webtoon::Slice>();
    }
    const int run = webtoonRunStart(sourcePage);
    if (run < 0 || run >= webtoonRunSlices.size()) {
        return QVector<Webtoon::Slice>();
    }
    const QVector<Webtoon::BandedSlice> &slices = webtoonRunSlices.at(run);
    if (slice >= slices.size()) {
        return QVector<Webtoon::Slice>();
    }
    return slices.at(slice).bands;
}

QVector<Webtoon::Slice> Render::displaySliceBandsOf(int sourcePage, int slice) const
{
    if (!isWebtoonActive() || sourcePage < 0 || slice < 0) {
        return QVector<Webtoon::Slice>();
    }
    const QVector<Webtoon::BandedSlice> *table = webtoonDisplayTableFor(sourcePage);
    if (table == nullptr || slice >= table->size()) {
        return QVector<Webtoon::Slice>();
    }
    return table->at(slice).bands;
}

const QVector<Webtoon::BandedSlice> *Render::webtoonDisplayTableFor(int page) const
{
    if (page < 0 || page >= webtoonShapes.size()) {
        return nullptr;
    }
    if (webtoonProvisionalDisplayFor(page)) {
        return &webtoonProvisionalSlices;
    }
    const int run = webtoonRunStart(page);
    if (run < 0 || run >= webtoonRunSlices.size()) {
        return nullptr;
    }
    return &webtoonRunSlices.at(run);
}

bool Render::webtoonProvisionalCoversPage(int page) const
{
    if (webtoonProvisionalSlices.isEmpty() || page < webtoonProvisionalStart || page > webtoonProvisionalLast) {
        return false;
    }
    for (const Webtoon::BandedSlice &slice : webtoonProvisionalSlices) {
        for (const Webtoon::Slice &band : slice.bands) {
            if (band.sourcePage == page) {
                return true;
            }
        }
    }
    return false;
}

bool Render::webtoonProvisionalDisplayFor(int page) const
{
    return webtoonProvisionalCoversPage(page) && !webtoonPageIsCut(page);
}

bool Render::isWebtoonProvisionalView() const
{
    return isWebtoonActive() && !webtoonProvisionalSlices.isEmpty() && webtoonProvisionalDisplayFor(currentIndex);
}

int Render::currentWebtoonSliceSourcePage() const
{
    const QVector<Webtoon::Slice> bands = displaySliceBandsOf(currentIndex, currentSliceIndex);
    if (!bands.isEmpty() && bands.first().sourcePage >= 0) {
        return bands.first().sourcePage;
    }
    return currentIndex;
}

void Render::sliceRangeOf(int sourcePage, int slice, int *top, int *bottom) const
{
    *top = -1;
    *bottom = -1;
    const QVector<Webtoon::Slice> bands = displaySliceBandsOf(sourcePage, slice);
    if (bands.isEmpty()) {
        return;
    }
    // The rows of the page the slice starts on. A slice that crosses a seam
    // continues on the next page and `sliceBandsOf` reports both bands.
    *top = bands.first().top;
    *bottom = bands.first().bottom;
}

bool Render::currentWebtoonCut(int *page, int *top, int *bottom, int *bands, Webtoon::CutRule *rule) const
{
    if (!isWebtoonActive()) {
        return false;
    }
    const bool provisional = webtoonProvisionalDisplayFor(currentIndex);
    const QVector<Webtoon::BandedSlice> *slices = webtoonDisplayTableFor(currentIndex);
    if (slices == nullptr || currentSliceIndex < 0 || currentSliceIndex >= slices->size()) {
        return false;
    }
    const QVector<Webtoon::Slice> &pageBands = slices->at(currentSliceIndex).bands;
    if (pageBands.isEmpty()) {
        return false;
    }
    if (page != nullptr) {
        *page = pageBands.first().sourcePage;
    }
    if (top != nullptr) {
        *top = pageBands.first().top;
    }
    if (bottom != nullptr) {
        *bottom = pageBands.first().bottom;
    }
    if (bands != nullptr) {
        *bands = pageBands.size();
    }
    if (rule != nullptr) {
        *rule = provisional ? webtoonProvisionalOrigins.value(currentSliceIndex).rule
                            : webtoonRunOrigins.value(webtoonRunStart(currentIndex)).value(currentSliceIndex).rule;
    }
    return true;
}

namespace {

// The words the cut table and the panel use for a rule. Not translated here: the
// file is a diagnostic that the reader may attach to a report, and a fixed word
// is easier to search for than the interface language of the day.
const char *cutRuleName(Webtoon::CutRule rule)
{
    switch (rule) {
    case Webtoon::CutRule::Start:
        return "start";
    case Webtoon::CutRule::Gap:
        return "gap";
    case Webtoon::CutRule::Height:
        return "height";
    case Webtoon::CutRule::Seam:
        return "seam";
    case Webtoon::CutRule::Manual:
        return "manual";
    case Webtoon::CutRule::Dialogue:
        return "dialogue";
    case Webtoon::CutRule::Balloon:
        return "balloon";
    case Webtoon::CutRule::Aspect:
        return "aspect";
    case Webtoon::CutRule::HardBlank:
        return "hard-blank";
    case Webtoon::CutRule::Grid:
        return "grid";
    case Webtoon::CutRule::GapAudit:
        return "gap-audit";
    case Webtoon::CutRule::Gutter:
        return "gutter";
    case Webtoon::CutRule::Step:
        return "step";
    }
    return "unknown";
}

const char *cutRejectName(Webtoon::CutReject reason)
{
    switch (reason) {
    case Webtoon::CutReject::Fold:
        return "fold";
    case Webtoon::CutReject::Dialogue:
        return "dialogue";
    case Webtoon::CutReject::Thin:
        return "thin";
    case Webtoon::CutReject::Text:
        return "text";
    case Webtoon::CutReject::Artwork:
        return "artwork";
    case Webtoon::CutReject::NoGap:
        return "no-gap";
    }
    return "unknown";
}

} // namespace

QString Render::exportWebtoonCuts() const
{
    if (!isWebtoonActive() || comicPath.isEmpty()) {
        return QString();
    }
    // The table is the state of the whole book, and it is only worth reading once
    // every page has been measured and every run cut from that measurement. Until
    // then it would describe a book that no longer exists (a page boundary taken
    // from a half-measured strip), which is worse than no table at all.
    if (!isWebtoonComplete() || webtoonAllRunsDirty || webtoonCutPending) {
        return QString();
    }
    QDir().mkpath(Webtoon::Cache::directory());
    const QString path = Webtoon::Cache::cutsPathFor(comicPath);
    QFile file(path);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate | QIODevice::Text)) {
        return QString();
    }

    QTextStream out(&file);
    out.setEncoding(QStringConverter::Utf8);

    out << "# yacreader webtoon cut table\n";
    out << "# comic: " << comicPath << "\n";
    out << "# file pages: " << webtoonShapes.size() << ", virtual pages: " << webtoonVirtualTotal << "\n";
    const int width = webtoonSizes.isEmpty() ? 0 : webtoonSizes.first().width();
    out << "# settings: aspect " << QString::number(webtoonPageAspect, 'f', 2) << "x ("
        << qRound(webtoonPageAspect * width) << " px), smallest drawing "
        << QString::number(webtoonMinPanelAspect, 'f', 2) << "x (" << qRound(webtoonMinPanelAspect * width) << " px)\n";
    out << "# columns: virtual page<TAB>bands (file page 1-based:top-bottom, rows 0-based)<TAB>height<TAB>rule<TAB>folded\n";

    int virtualPage = 0;
    QVector<QPair<int, QVector<Webtoon::RejectedCut>>> rejections;
    for (int run = 0; run < webtoonRunSlices.size(); ++run) {
        if (webtoonRunFirst.value(run, -1) != run) {
            continue;
        }
        if (!webtoonRunRejections.value(run).isEmpty()) {
            rejections.append({ run, webtoonRunRejections.at(run) });
        }
        const QVector<Webtoon::BandedSlice> &slices = webtoonRunSlices.at(run);
        const QVector<Webtoon::SliceOrigin> &origins = webtoonRunOrigins.value(run);
        for (int slice = 0; slice < slices.size(); ++slice) {
            const Webtoon::BandedSlice &banded = slices.at(slice);
            const Webtoon::SliceOrigin origin = origins.value(slice);
            out << ++virtualPage << '\t';
            for (int band = 0; band < banded.bands.size(); ++band) {
                if (band > 0) {
                    out << ' ';
                }
                out << banded.bands.at(band).sourcePage + 1 << ':' << banded.bands.at(band).top << '-'
                    << banded.bands.at(band).bottom;
            }
            out << '\t' << banded.height() << '\t' << cutRuleName(origin.rule) << '\t'
                << (origin.folded ? "yes" : "no") << "\n";
        }
    }

    out << "# cuts the page aspect limit did not take: file page row<TAB>wanted file page row<TAB>reason\n";
    for (const QPair<int, QVector<Webtoon::RejectedCut>> &runRejections : std::as_const(rejections)) {
        for (const Webtoon::RejectedCut &rejection : runRejections.second) {
            int page = -1;
            int row = 0;
            page = webtoonPageAt(runRejections.first, rejection.row, &row);
            int wantedPage = -1;
            int wantedRow = 0;
            wantedPage = webtoonPageAt(runRejections.first, rejection.wanted, &wantedRow);
            // A `!` keeps these apart from the one line per page above: a reader
            // counting lines counts pages, not explanations.
            out << '!' << page + 1 << ':' << row << '\t' << wantedPage + 1 << ':' << wantedRow << '\t'
                << cutRejectName(rejection.reason) << "\n";
        }
    }
    return path;
}

QString Render::webtoonDatasetPath() const
{
    if (comicPath.isEmpty()) {
        return QString();
    }
    const QFileInfo info(comicPath);
    if (info.isDir()) {
        return QDir(info.absolutePath()).filePath(info.fileName() + QStringLiteral(".ywc.dataset.json"));
    }
    return info.absoluteFilePath() + QStringLiteral(".ywc.dataset.json");
}

bool Render::exportWebtoonDataset(const QString &path) const
{
    if (path.isEmpty() || !isWebtoonActive() || comicPath.isEmpty()) {
        return false;
    }
    Webtoon::Sidecar::Document document;
    if (!webtoonSliceDocument(&document, false)) {
        return false;
    }

    QJsonObject root;
    root.insert(QStringLiteral("format"), QStringLiteral("yacreader-webtoon-dataset"));
    root.insert(QStringLiteral("formatVersion"), 1);
    root.insert(QStringLiteral("_readme"),
                QStringLiteral("One object per file page: the machine's empty bands and whether its content was "
                               "measured. cutData is the file next to the comic as it would be written now: its "
                               "userMarks are the reader's corrections and its cuts are present only when the book "
                               "is complete. Pages are 1-based, rows are 0-based, like the cut data."));
    QJsonObject generator;
    generator.insert(QStringLiteral("name"), QStringLiteral("YACReader"));
    generator.insert(QStringLiteral("version"), QString::fromLatin1(VERSION));
    root.insert(QStringLiteral("generator"), generator);
    root.insert(QStringLiteral("savedAt"), QDateTime::currentDateTimeUtc().toString(Qt::ISODate));

    // The sidecar document already holds the pages, the seams, the settings and
    // the reader's layer; the dataset adds the machine's own measurement, which
    // the sidecar only carries as the optional blob.
    const QJsonDocument cutData = QJsonDocument::fromJson(Webtoon::Sidecar::toJson(document));
    root.insert(QStringLiteral("cutData"), cutData.object());

    QJsonObject counts;
    counts.insert(QStringLiteral("pages"), webtoonShapes.size());
    counts.insert(QStringLiteral("pagesMeasured"), webtoonShapesMeasured);
    counts.insert(QStringLiteral("contentMeasured"), webtoonMeasuredContentPages());
    counts.insert(QStringLiteral("seamsTotal"), webtoonSeams.size());
    counts.insert(QStringLiteral("seamsKnown"), webtoonSeamPairsMeasured());
    counts.insert(QStringLiteral("seamsGivenUp"), webtoonSeamGivenUp.size());
    counts.insert(QStringLiteral("virtualPages"), webtoonVirtualTotal);
    counts.insert(QStringLiteral("complete"), isWebtoonComplete() && !webtoonCutPending);
    root.insert(QStringLiteral("counts"), counts);

    QJsonArray pages;
    for (int page = 0; page < webtoonShapes.size(); ++page) {
        QJsonObject entry;
        entry.insert(QStringLiteral("page"), page + 1);
        entry.insert(QStringLiteral("width"), webtoonShapes.at(page).width);
        entry.insert(QStringLiteral("height"), webtoonShapes.at(page).height);
        entry.insert(QStringLiteral("contentMeasured"), webtoonContentMeasured.value(page, false));
        QJsonArray bands;
        const QVector<Webtoon::EmptyBand> &pageBands = webtoonBands.value(page);
        for (const Webtoon::EmptyBand &band : pageBands) {
            QJsonObject entryBand;
            entryBand.insert(QStringLiteral("top"), band.top);
            entryBand.insert(QStringLiteral("bottom"), band.bottom);
            entryBand.insert(QStringLiteral("red"), band.red);
            entryBand.insert(QStringLiteral("green"), band.green);
            entryBand.insert(QStringLiteral("blue"), band.blue);
            entryBand.insert(QStringLiteral("drift"), band.drift);
            entryBand.insert(QStringLiteral("neutral"), band.neutral);
            entryBand.insert(QStringLiteral("uniform"), band.uniform);
            bands.append(entryBand);
        }
        entry.insert(QStringLiteral("bands"), bands);
        pages.append(entry);
    }
    root.insert(QStringLiteral("pages"), pages);

    // A pair the sweep settled because its pages never arrived is part of what the
    // table could not see; a tuning script has to know before it trusts a seam.
    QList<int> givenUp = webtoonSeamGivenUp.values();
    std::sort(givenUp.begin(), givenUp.end());
    QJsonArray givenUpSeams;
    for (const int pair : std::as_const(givenUp)) {
        givenUpSeams.append(pair + 1);
    }
    root.insert(QStringLiteral("seamsGivenUp"), givenUpSeams);

    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly)) {
        return false;
    }
    file.write(QJsonDocument(root).toJson(QJsonDocument::Indented));
    return file.commit();
}

bool Render::webtoonSliceDocument(Webtoon::Sidecar::Document *document, bool withMeasurement) const
{
    if (document == nullptr || !isWebtoonActive() || comicPath.isEmpty()) {
        return false;
    }
    // The file is a snapshot of what the reader knows now, not a verdict on the
    // whole book (0019). The pages, the seams and the reader's layer are each
    // final as soon as they are measured, so a book that is still being analysed
    // writes them and the next open continues from there. The two parts that
    // would describe a book that does not exist yet - the cut table and the
    // measurement - wait for the complete book, and `kind.complete` says whether
    // this file carries them.
    const bool tablesFinal = isWebtoonCutTableFinal() && !webtoonAllRunsDirty;

    QVector<Webtoon::Sidecar::Cut> cuts;
    QVector<Webtoon::Sidecar::Rejection> rejections;
    int virtualPage = 0;
    for (int run = 0; tablesFinal && run < webtoonRunSlices.size(); ++run) {
        if (webtoonRunFirst.value(run, -1) != run) {
            continue;
        }
        // The table of a run that is published is the table the book is cut to:
        // a page is published only once its window is measured, so the part the
        // reader reached and the part cut in one pass over the same measurement
        // are the same table (`webtoonIncrementalCutMatchesTheOneShotCut`), and
        // `webtoonWritesTheCutDataNextToTheComic` compares this file with it.
        // Cutting every run again from its first row here would say the same thing
        // and cost 2.7 s on a 463 page book, on the thread that draws the page.
        const QVector<Webtoon::BandedSlice> &slices = webtoonRunSlices.at(run);
        const QVector<Webtoon::SliceOrigin> &origins = webtoonRunOrigins.value(run);
        for (int slice = 0; slice < slices.size(); ++slice) {
            const Webtoon::SliceOrigin origin = origins.value(slice);
            Webtoon::Sidecar::Cut cut;
            cut.virtualPage = ++virtualPage;
            cut.bands = slices.at(slice).bands;
            cut.rule = origin.rule;
            cut.folded = origin.folded;
            cuts.append(cut);
        }
        for (const Webtoon::RejectedCut &rejection : webtoonRunRejections.value(run)) {
            Webtoon::Sidecar::Rejection rejected;
            rejected.page = webtoonPageAt(run, rejection.row, &rejected.row) + 1;
            rejected.wantedPage = webtoonPageAt(run, rejection.wanted, &rejected.wantedRow) + 1;
            rejected.reason = rejection.reason;
            rejections.append(rejected);
        }
    }

    // The settings the cuts were made under, so the file explains itself years
    // later and a cut can be reproduced from it alone.
    Webtoon::Sidecar::Settings settings = webtoonSidecarSettings();

    // A partial table is what the next open would measure again, and the blob is
    // 26 MB: neither is written until the whole book is final.
    *document = Webtoon::Sidecar::documentFrom(webtoonState(), comicPath, settings, cuts, rejections,
                                               withMeasurement && tablesFinal);
    // `kind.complete` is about the cut table in this file, not about the page
    // shapes: a file that carries no cuts is a snapshot, and the reader must not
    // be asked for them on the way back in.
    document->complete = tablesFinal;
    return true;
}

Webtoon::Sidecar::Settings Render::webtoonSidecarSettings() const
{
    Webtoon::Sidecar::Settings settings;
    settings.gapMode = webtoonGapMode;
    settings.bandDrift = webtoonBandDrift;
    settings.gapMarginMode = webtoonGapMarginMode;
    settings.gapMarginPixels = webtoonGapMarginPixels;
    settings.gapMarginPercent = webtoonGapMarginPercent;
    settings.pageAspect = webtoonPageAspect;
    settings.minPanelAspect = webtoonMinPanelAspect;
    settings.widthTolerance = qBound(0, webtoonWidthTolerance, 10) / 100.0;
    settings.dialogueOvershoot = Webtoon::SliceSettings().dialogueOvershoot;
    return settings;
}

bool Render::webtoonRescanDocument(Webtoon::State *state, Webtoon::Sidecar::Document *document) const
{
    // A re-measure is available for any book that has been decided, including a
    // page manga: the reader may be forgetting a measurement that was made when
    // the book read as a webtoon. It is not limited to the active cut.
    if (comic == nullptr || comicPath.isEmpty() || !webtoonDetectionDone) {
        return false;
    }
    const Webtoon::State rescan = Webtoon::stateForRescan(webtoonState());
    if (state != nullptr) {
        *state = rescan;
    }
    if (document != nullptr) {
        *document = Webtoon::Sidecar::documentFrom(rescan, comicPath, webtoonSidecarSettings(), { }, { }, false);
    }
    return true;
}

quint8 Render::sliceTransform(int sourcePage, int slice) const
{
    if (!webtoonRotations.isEmpty()) {
        const QVector<Webtoon::Slice> bands = sliceBandsOf(sourcePage, slice);
        for (const Webtoon::TransformMark &mark : webtoonRotations) {
            for (const Webtoon::Slice &band : bands) {
                if (mark.page == band.sourcePage && mark.row >= band.top && mark.row < band.bottom) {
                    return mark.transform;
                }
            }
        }
    }
    // A slice without a mark of its own follows the orientation of the file page
    // it is cut from; a page manga has no bands and goes straight here.
    return pageTransformOf(sourcePage);
}

quint8 Render::pageTransformOf(int page) const
{
    return pageTransformValues.value(page, Webtoon::kTransformUpright);
}

void Render::setStoredPageTransforms(const QHash<int, quint8> &transforms)
{
    pageTransformValues.clear();
    for (auto it = transforms.constBegin(); it != transforms.constEnd(); ++it) {
        const quint8 transform = it.value() & 7;
        if (it.key() >= 0 && transform != Webtoon::kTransformUpright) {
            pageTransformValues.insert(it.key(), transform);
        }
    }
    invalidate();
    update();
}

quint8 Render::currentPageTransform() const
{
    return sliceTransform(currentIndex, currentSliceIndex);
}

bool Render::isCurrentPageRotated() const
{
    return currentPageTransform() != 0;
}

bool Render::displayedUnitIsRotated() const
{
    return imageRotation != 0 || currentPageTransform() != 0;
}

QString Render::displayedUnitKey()
{
    if (isWebtoonActive()) {
        const QVector<Webtoon::Slice> bands = displaySliceBandsOf(currentIndex, currentSliceIndex);
        if (!bands.isEmpty()) {
            QStringList parts;
            parts.reserve(bands.size());
            for (const Webtoon::Slice &band : bands) {
                parts.append(QStringLiteral("%1:%2:%3").arg(band.sourcePage).arg(band.top).arg(band.bottom));
            }
            return parts.join(QLatin1Char('|'));
        }
    }
    QString key = QStringLiteral("pages:%1").arg(currentIndex);
    const int pageCount = int(numPages());
    if (doublePage && currentIndex + 1 < pageCount) {
        key += QStringLiteral(",%1").arg(currentIndex + 1);
    } else if (!isWebtoonActive() && spreadJoinActive() && pageStartsJoinedSpread(currentIndex) &&
               currentIndex + 1 < pageCount) {
        key += QStringLiteral(",%1").arg(currentIndex + 1);
    }
    return key;
}

QTransform Render::displayedUnitTransform() const
{
    QTransform page;
    const quint8 transform = currentPageTransform();
    const int quarter = Webtoon::transformRotation(transform);
    if (quarter != 0) {
        page.rotate(quarter * 90); // Qt turns clockwise for a positive angle
    }
    if (Webtoon::transformMirrored(transform)) {
        QTransform mirror;
        mirror.scale(-1, 1);
        page = page * mirror;
    }
    QTransform view;
    if (imageRotation > 0) {
        view.rotate(int(imageRotation));
    }
    return view * page;
}

QImage Render::uprightDisplayedUnit()
{
    QImage first = webtoonPageImage(currentIndex);
    if (first.isNull()) {
        return { };
    }
    const int pageCount = int(numPages());
    const bool pair = (doublePage && currentIndex + 1 < pageCount) ||
            (!isWebtoonActive() && spreadJoinActive() && pageStartsJoinedSpread(currentIndex) &&
             currentIndex + 1 < pageCount);
    if (!pair) {
        return first;
    }
    const QImage second = webtoonPageImage(currentIndex + 1);
    if (second.isNull()) {
        return first;
    }
    // A pair is scaled before it is composed, not after: two pages of a book
    // whose strips are nearly eight megapixels each would otherwise be stitched
    // into an image no recognizer should be handed.
    const qreal scale = Webtoon::recognisedScale(first.width() + second.width(),
                                                 qMax(first.height(), second.height()));
    const auto shrink = [scale](const QImage &image) {
        if (scale >= 1.0) {
            return image;
        }
        return image.scaled(qMax(1, qRound(image.width() * scale)),
                            qMax(1, qRound(image.height() * scale)),
                            Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
    };
    const QImage left = shrink(first);
    const QImage right = shrink(second);
    QImage composed(left.width() + right.width(), qMax(left.height(), right.height()),
                    QImage::Format_ARGB32_Premultiplied);
    composed.fill(Qt::transparent);
    QPainter painter(&composed);
    painter.drawImage(0, 0, left);
    painter.drawImage(left.width(), 0, right);
    painter.end();
    return composed;
}

void Render::transformCurrentPage(Webtoon::PageTransform operation)
{
    // The buttons compose on the picture the reader sees now: a mirror reverses
    // an existing quarter turn, and pressing the same mirror again cancels it.
    const quint8 transform = Webtoon::composeTransform(currentPageTransform(), operation);

    // A slice with a mark of its own belongs to the webtoon state, where a re-cut
    // can find it again by drawing. Everything else — a page manga, a spread, a
    // whole webtoon page — is orientation of the file page and goes to the page
    // store.
    if (isWebtoonActive()) {
        const QVector<Webtoon::Slice> bands = sliceBandsOf(currentIndex, currentSliceIndex);
        if (!bands.isEmpty()) {
            int existing = -1;
            for (int index = 0; index < webtoonRotations.size(); ++index) {
                const Webtoon::TransformMark &candidate = webtoonRotations.at(index);
                for (const Webtoon::Slice &band : bands) {
                    if (candidate.page == band.sourcePage && candidate.row >= band.top && candidate.row < band.bottom) {
                        existing = index;
                        break;
                    }
                }
                if (existing >= 0) {
                    break;
                }
            }

            if (existing >= 0) {
                // Upright again is no mark at all: a re-cut of the book then
                // follows the measurement instead of showing a stale orientation.
                if (transform == Webtoon::kTransformUpright) {
                    webtoonRotations.removeAt(existing);
                } else {
                    webtoonRotations[existing].transform = transform;
                }
            } else if (transform != Webtoon::kTransformUpright) {
                Webtoon::TransformMark mark;
                mark.page = bands.first().sourcePage;
                mark.row = bands.first().top;
                mark.transform = transform;
                webtoonRotations.append(mark);
            }

            invalidate();
            update();
            saveWebtoonState();
            emit webtoonSlicingChanged();
            return;
        }
    }

    // The displayed unit: the page on screen, and its other half when two file
    // pages are shown as one picture. A spread is one picture even in single
    // page mode when the join is active.
    QList<int> pages { currentIndex };
    const int pageCount = int(numPages());
    if (doublePage && currentIndex + 1 < pageCount) {
        pages.append(currentIndex + 1);
    } else if (!isWebtoonActive() && spreadJoinActive() && pageStartsJoinedSpread(currentIndex) &&
               currentIndex + 1 < pageCount) {
        pages.append(currentIndex + 1);
    }

    bool changed = false;
    for (int page : pages) {
        if (page < 0 || page >= pageCount) {
            continue;
        }
        if (transform == Webtoon::kTransformUpright) {
            changed = pageTransformValues.remove(page) || changed;
        } else if (pageTransformValues.value(page, Webtoon::kTransformUpright) != transform) {
            pageTransformValues.insert(page, transform);
            changed = true;
        }
    }
    if (!changed) {
        return;
    }

    invalidate();
    update();
    emit pageTransformsChanged();
    // The page number and the menu tick follow the orientation too.
    emit webtoonSlicingChanged();
}

int Render::webtoonSliceCoveringPage(int sourcePage) const
{
    // The top rows of a page may have been dropped as blank, so "row 0" is not
    // necessarily on screen: land on the first slice that shows this page.
    const bool provisional = webtoonProvisionalDisplayFor(sourcePage);
    const QVector<Webtoon::BandedSlice> *table = provisional ? &webtoonProvisionalSlices : nullptr;
    if (!provisional) {
        const int run = webtoonRunStart(sourcePage);
        if (run < 0 || run >= webtoonRunSlices.size()) {
            return 0;
        }
        table = &webtoonRunSlices.at(run);
    }
    for (int index = 0; index < table->size(); ++index) {
        for (const Webtoon::Slice &band : table->at(index).bands) {
            if (band.sourcePage == sourcePage) {
                return index;
            }
        }
    }
    return 0;
}

bool Render::webtoonPageIsCut(int sourcePage) const
{
    const int run = webtoonRunStart(sourcePage);
    if (run < 0 || run >= webtoonRunSlices.size()) {
        return false;
    }
    const QVector<Webtoon::BandedSlice> &table = webtoonRunSlices.at(run);
    if (table.isEmpty() || table.last().bands.isEmpty()) {
        return false;
    }
    // The cut is sequential: a table whose last band still sits on an earlier
    // page cannot show this one yet.
    if (table.last().bands.last().sourcePage < sourcePage) {
        return false;
    }
    for (const Webtoon::BandedSlice &slice : table) {
        for (const Webtoon::Slice &band : slice.bands) {
            if (band.sourcePage == sourcePage) {
                return true;
            }
        }
    }
    return false;
}

int Render::webtoonRunCutFrontier(int runStart) const
{
    if (runStart < 0 || runStart >= webtoonRunSlices.size() ||
        webtoonRunFirst.value(runStart, -1) != runStart) {
        return -1;
    }
    const int runLast = webtoonRunLast.value(runStart, runStart);
    const QVector<Webtoon::BandedSlice> &table = webtoonRunSlices.at(runStart);
    if (table.isEmpty() || table.last().bands.isEmpty()) {
        return runStart;
    }
    const Webtoon::Slice &band = table.last().bands.last();
    const int pageHeight = webtoonShapes.value(band.sourcePage).height;
    if (pageHeight > 0 && band.bottom < pageHeight) {
        return band.sourcePage;
    }
    if (band.sourcePage < runLast) {
        return band.sourcePage + 1;
    }
    return -1;
}

void Render::focusWebtoonPage(int sourcePage)
{
    if (!webtoonDetected || !webtoonSlicingEnabled) {
        return;
    }
    const int pageCount = webtoonShapes.size();
    if (sourcePage <= 0 || sourcePage >= pageCount) {
        return;
    }
    if (webtoonPageIsCut(sourcePage)) {
        return;
    }
    // The page may not be in memory yet: reading it on its own is what makes the
    // jump fast. Both neighbours are asked for as well, because the window of a
    // page is the page above, the page, and the page below.
    //
    // What is *not* done here is the cut. Starting one at the page the reader
    // jumped to made a file boundary out of a place they merely looked at: the
    // page above was then the end of a run, so it was cut before its seam was
    // measured, and freezing kept that cut even after the seam said the drawing
    // continued. The page stays whole until the window below is measured.
    requestWebtoonPageBytes(sourcePage - 1);
    requestWebtoonPageBytes(sourcePage);
    requestWebtoonPageBytes(sourcePage + 1);
    if (webtoonShapes.value(sourcePage).isValid()) {
        sampleWebtoonJoins();
        sampleWebtoonContent();
    }
    scheduleWebtoonRebuild();
}

bool Render::webtoonPageWindowReady(int runStart, int runLast, int page) const
{
    // The rule lives in the slicer, with the cut it guards, so the same function
    // the reader obeys is the one the tests assert.
    return Webtoon::pageWindowReady(webtoonEffectiveSeams, webtoonContentMeasured, runStart, runLast, page);
}

int Render::webtoonSliceForRow(int sourcePage, int row) const
{
    const QVector<Webtoon::BandedSlice> *table = webtoonDisplayTableFor(sourcePage);
    if (table == nullptr) {
        return 0;
    }
    // `sliceForRow` is the one lookup (W82, 0038, 0044): the band containing the
    // row, the next band below a dropped range, or the last band above a range
    // that reaches the end of the page.
    const int index = Webtoon::sliceForRow(*table, sourcePage, row);
    return index >= 0 ? index : 0;
}

void Render::anchorWebtoonToRow(int sourcePage, int row)
{
    currentIndex = qBound(0, sourcePage, qMax(0, totalSourcePages() - 1));
    // The anchor is the same rule as a jump (W82, 0038, 0044): the band that
    // holds the row, the next band below it, or the last band above a row past
    // the page. A top trim drops the rows the row was on, so the band below is
    // the piece that continues the drawing; the band above it is what the reader
    // just hid.
    currentSliceIndex = webtoonSliceForRow(currentIndex, row);
}

int Render::virtualPageOf(int sourcePage, int slice) const
{
    if (webtoonVirtualPrefix.isEmpty() || sourcePage < 0 || sourcePage >= totalSourcePages()) {
        return -1;
    }
    const int run = webtoonRunStart(sourcePage);
    if (run < 0 || run + 1 >= webtoonVirtualPrefix.size()) {
        return -1;
    }
    return webtoonVirtualPrefix.at(run) + qMax(0, slice);
}

bool Render::viewForVirtualPage(int virtualPage, int *sourcePage, int *slice) const
{
    if (webtoonVirtualPrefix.isEmpty() || virtualPage < 0 || virtualPage >= webtoonVirtualTotal) {
        return false;
    }

    const auto it = std::upper_bound(webtoonVirtualPrefix.cbegin(), webtoonVirtualPrefix.cend(), virtualPage);
    const int index = static_cast<int>(it - webtoonVirtualPrefix.cbegin()) - 1;
    if (index < 0 || index >= totalSourcePages()) {
        return false;
    }
    if (sourcePage != nullptr) {
        *sourcePage = index;
    }
    if (slice != nullptr) {
        *slice = virtualPage - webtoonVirtualPrefix.at(index);
    }
    return true;
}

QByteArray Render::getRawPage(int page) const
{
    if (comic == nullptr)
        return QByteArray();

    // Pages read on demand live outside the loader's array; the continuous strip
    // has to see them too (W132/W69 follow-up: original pages of a long book).
    return rawDataForPage(page);
}

void Render::prepareWebtoonPage(int sourcePage)
{
    requestWebtoonPageBytes(sourcePage);
}

QString Render::pageFileName(int page) const
{
    if (comic == nullptr)
        return QString();

    return comic->pageFileName(page);
}

QByteArray Render::rawDataForPage(int sourcePage) const
{
    if (comic == nullptr || sourcePage < 0 || sourcePage >= totalSourcePages()) {
        return QByteArray();
    }
    {
        // A page read on demand lives here, not in the comic: the loader owns the
        // comic's page array on its own thread.
        QReadLocker locker(&webtoonLoadedLock);
        const auto cached = webtoonLoadedPages.constFind(sourcePage);
        if (cached != webtoonLoadedPages.constEnd()) {
            return cached.value();
        }
    }
    return comic->getRawData()->at(sourcePage);
}

// Reads one page on its own for a jump. Nothing happens while the sequential
// loader has already produced it, and a comic that cannot do it (a PDF) keeps the
// old behaviour: the sweep reaches the page when the loader does.
void Render::requestWebtoonPageBytes(int page)
{
    if (comic == nullptr || page < 0 || page >= totalSourcePages() || !comic->canLoadPageOnDemand()) {
        return;
    }
    {
        QReadLocker locker(&webtoonLoadedLock);
        if (webtoonLoadedPages.contains(page) || webtoonPageLoadPending.contains(page)) {
            return;
        }
    }
    if (!rawDataForPage(page).isEmpty()) {
        return;
    }
    webtoonPageLoadPending.insert(page);
    Comic *const source = comic;
    Render *const target = this;
    webtoonLoadPool.start(QRunnable::create([source, target, page] {
        const QByteArray data = source->loadPageOnDemand(page);
        QMetaObject::invokeMethod(
                target, [target, page, data] { target->onWebtoonPageBytesLoaded(page, data); }, Qt::QueuedConnection);
    }));
}

void Render::onWebtoonPageBytesLoaded(int page, const QByteArray &data)
{
    webtoonPageLoadPending.remove(page);
    if (page < 0 || page >= totalSourcePages()) {
        return;
    }
    if (data.isEmpty()) {
        // The page could not be read on its own: the sweep will reach it when the
        // sequential loader does. If the loader is already done, this is the
        // moment the page becomes a stable "not available" rather than a wait.
        if (page >= currentIndex - 1 && page <= currentIndex + 1) {
            update();
        }
        return;
    }
    {
        QWriteLocker locker(&webtoonLoadedLock);
        webtoonLoadedPages.insert(page, data);
    }
    // One readiness rule (W89, 0043): a page is renderable whatever read it. The
    // sequential loader writes the same table, and `render()` must not refuse a
    // page whose bytes are already here.
    if (page < pagesReady.size()) {
        pagesReady[page] = true;
    }
    // The same announcement the sequential loader makes, so every surface that
    // shows a page hears about a page read on demand too (W128).
    emit imageLoaded(page);
    // New bytes may decode where the previous ones did not.
    for (auto it = webtoonFailedSlices.begin(); it != webtoonFailedSlices.end();) {
        if (static_cast<int>(*it >> 32) == page) {
            it = webtoonFailedSlices.erase(it);
        } else {
            ++it;
        }
    }
    // The page has bytes now: the two seams beside it are worth asking for again,
    // even if the sweep had settled them as unreadable.
    webtoonSeamGivenUp.remove(page - 1);
    webtoonSeamGivenUp.remove(page);
    // The page now has bytes: its shape can be measured and its content asked for.
    // The seam beside it may also become measurable now.
    measureWebtoonPage(page);
    sampleWebtoonJoins();
    sampleWebtoonContent();
    if (page >= currentIndex - 1 && page <= currentIndex + 1) {
        // The page on screen, or the one above or below it, is now readable: the
        // cut of the page the reader is looking at may be waiting for it.
        invalidate();
        update();
    }
}

bool Render::webtoonPageUnavailable(int page) const
{
    if (!isWebtoonActive() || !webtoonSourceLoadingFinished) {
        return false;
    }
    {
        QReadLocker locker(&webtoonLoadedLock);
        if (webtoonLoadedPages.contains(page)) {
            return false;
        }
    }
    return !webtoonPageLoadPending.contains(page);
}

qint64 Render::webtoonSliceKey(int page, int slice)
{
    return (static_cast<qint64>(page) << 32) | static_cast<quint32>(slice);
}

bool Render::pageIsReady(int sourcePage) const
{
    return sourcePage >= 0 && sourcePage < pagesReady.size() && pagesReady.at(sourcePage);
}

bool Render::currentPageIsUnavailable() const
{
    if (!loadedComic) {
        return false;
    }
    if (currentPageBufferedIndex < 0 || currentPageBufferedIndex >= buffer.size()) {
        return true;
    }
    // The picture may arrive between the caller taking its copy and this
    // question: an image in the slot means the page is here, not missing.
    if (!buffer.at(currentPageBufferedIndex)->isNull()) {
        return false;
    }
    if (pageCannotBeRendered(currentIndex)) {
        return true;
    }
    // A worker owns the slot: the slice is being made.
    if (pageRenders.at(currentPageBufferedIndex) != nullptr) {
        return false;
    }
    if (!isWebtoonActive()) {
        // A page the loader has not delivered yet is on its way; a page it
        // finished without is not.
        if (currentIndex < failedPages.size() && failedPages.at(currentIndex)) {
            return true;
        }
        return webtoonSourceLoadingFinished || (currentIndex < pagesReady.size() && pagesReady.at(currentIndex));
    }
    // The one terminal rule (W89): a page settled as unavailable is not coming.
    // Anything else (bytes pending, the sweep still measuring) is a wait.
    return webtoonPageUnavailable(currentIndex);
}

// webtoon: called from PageRender::run, with `mutex` held. A long page is
// decoded once and every slice of it copies its band out of the shared image.
QImage Render::decodedSourcePage(int sourcePage)
{
    // Keep at most this much decoded. One page of this size is enough for a
    // page turn; two lets a step back be instant as well.
    constexpr qint64 kMaxDecodedBytes = 96LL * 1024 * 1024;

    {
        QMutexLocker locker(&decodedPagesMutex);
        const auto cached = decodedPages.constFind(sourcePage);
        if (cached != decodedPages.constEnd()) {
            decodedPageOrder.removeAll(sourcePage);
            decodedPageOrder.append(sourcePage);
            return cached.value();
        }
    }

    QImage image;
    if (!image.loadFromData(rawDataForPage(sourcePage))) {
        return QImage();
    }

    const qint64 bytes = qint64(image.width()) * image.height() * qint64(image.depth() / 8);
    QMutexLocker locker(&decodedPagesMutex);
    // Another thread may have decoded the same page while this one did: the
    // cache holds one copy, and it is the one every other reader already uses.
    const auto cached = decodedPages.constFind(sourcePage);
    if (cached != decodedPages.constEnd()) {
        decodedPageOrder.removeAll(sourcePage);
        decodedPageOrder.append(sourcePage);
        return cached.value();
    }
    while (!decodedPageOrder.isEmpty() && decodedPageBytes + bytes > kMaxDecodedBytes) {
        const int oldest = decodedPageOrder.takeFirst();
        const QImage dropped = decodedPages.take(oldest);
        decodedPageBytes -= qint64(dropped.width()) * dropped.height() * qint64(dropped.depth() / 8);
    }
    decodedPages.insert(sourcePage, image);
    decodedPageOrder.append(sourcePage);
    decodedPageBytes += bytes;
    return image;
}

bool Render::hasLoadedComic()
{
    if (comic != nullptr)
        return comic->loaded();
    return false;
}

void Render::setNumPages(unsigned int numPages)
{
    pagesReady.fill(false, numPages);
    pageSizes.fill(QSize(), numPages);
    failedPages.fill(false, numPages);
    doublePageNavigator.layout().reset(numPages, coverIsSinglePageSetting());
    resetDoublePageNavigation();

    // webtoon: the page count fixes the size of the measurement tables. The kind
    // of comic is decided for every book, whatever the slicing switch says; a
    // cache hit applies the stored classification right away, otherwise it
    // arrives as the page headers do. startWebtoonAnalysis() resets the tables.
    startWebtoonAnalysis();

    // spread-join: the page count is known now, so a stored scan can be adopted
    // or the scan can start.
    startSpreadAnalysis();
}

void Render::pageRawDataReady(int sourcePage)
{
    if (!hasLoadedComic())
        return;

    if (sourcePage < 0 || sourcePage >= pagesReady.size())
        return;

    const bool firstTime = !pagesReady[sourcePage];
    pagesReady[sourcePage] = true;

    // The view the reader is on must not move when a page size arrives: capture it
    // before the new shape reaches the navigator, then refresh it at the end.
    const auto viewBefore = currentDoublePageView();
    readPageSize(sourcePage);

    // The status line says how much of the file is in while the loader runs: the
    // measurement counters are stored values then, and a still number reads as a
    // stuck window (H37). Four updates a second are enough for one line.
    if (firstTime) {
        ++webtoonPagesDeliveredValue;
    }
    if (!webtoonSourceLoadingFinished) {
        const qint64 now = QDateTime::currentMSecsSinceEpoch();
        if (now - webtoonLoadProgressEmittedAt >= 250) {
            webtoonLoadProgressEmittedAt = now;
            emit webtoonProgressChanged();
        }
    }

    // webtoon: the header of every page is enough to decide the kind of comic
    // and to slice it, so the measurement starts as the pages arrive. Once the
    // decision is in, only a sliced webtoon keeps reading headers.
    if (!webtoonDetectionDone || (webtoonSlicingEnabled && !webtoonComplete)) {
        measureWebtoonPage(sourcePage);
    }
    // webtoon: a seam can only be sampled once both pages are here, and only a
    // sliced webtoon needs its seams and its content measured.
    if (webtoonDetected && webtoonSlicingEnabled) {
        sampleWebtoonJoins();
        // The page is here, so its content can be measured. The sweep asks for
        // the pages around the reader first and takes the rest of the book one
        // page at a time, so loading the whole file does not queue the whole
        // analysis at once.
        sampleWebtoonContent();
    }

    if (sourcePage == currentIndex) {
        update();
    } else if ((sourcePage < currentIndex && sourcePage > currentIndex - numLeftPages) ||
               (sourcePage > currentIndex && sourcePage < currentIndex + numRightPages)) {
        fillBuffer();
    }

    // spread-join: the background scan reads the raw pages, so it moves on as
    // soon as the comic has produced the next one.
    requestSpreadScan();

    // Without an automatic scan the manual grouping reads the page shapes from
    // the loader as they arrive, so it follows the ordinary double-page layout.
    if (spreadJoinActive() && !spreadAutomaticJoinActive()) {
        rebuildSpreadUnits();
    }

    refreshDoublePageView(viewBefore);
}

// the pages that could not be extracted are laid out as portrait pages, so their views can be shown
void Render::pageFailed(int page)
{
    if (page < 0 || page >= failedPages.size() || failedPages[page]) {
        return;
    }

    const auto viewBefore = currentDoublePageView();
    failedPages[page] = true;
    updatePageShape(page);
    if (spreadJoinActive() && !spreadAutomaticJoinActive()) {
        rebuildSpreadUnits();
    }
    refreshDoublePageView(viewBefore);
    showDoublePageViewWithFailedPages();
}

void Render::allPagesProcessed()
{
    if (!hasLoadedComic()) {
        return;
    }

    const auto viewBefore = currentDoublePageView();
    bool newFailedPages = false;
    for (int page = 0; page < pagesReady.size() && page < failedPages.size(); ++page) {
        if (!pagesReady[page] && !failedPages[page]) {
            failedPages[page] = true;
            updatePageShape(page);
            newFailedPages = true;
        }
    }
    if (newFailedPages && spreadJoinActive() && !spreadAutomaticJoinActive()) {
        rebuildSpreadUnits();
    }
    refreshDoublePageView(viewBefore);
    if (newFailedPages) {
        showDoublePageViewWithFailedPages();
    }
}

// sólo se renderiza la página, si ha habido un cambio de página
void Render::goTo(int index)
{
    clearPendingWebtoonPosition();
    if (isWebtoonActive()) {
        index = qBound(0, index, totalSourcePages() - 1);
    } else {
        if (!visiblePages.isEmpty()) {
            const int visible = snapToVisiblePage(index, 1);
            if (visible >= 0) {
                index = visible;
            }
        }
        // spread-join: a page in the middle of a pair lands on the first page of
        // the pair, so the spread is shown as one picture.
        index = snapToUnitStart(index);
    }

    const int wantedSlice = isWebtoonActive() ? webtoonSliceCoveringPage(index) : 0;
    if (isWebtoonActive()) {
        // A jump to a part of the book the sweep has not cut yet asks for that
        // part first. It does not cut anything: the page is shown whole until the
        // pages around it are measured.
        focusWebtoonPage(index);
    }
    const bool moved = currentIndex != index || (isWebtoonActive() && currentSliceIndex != wantedSlice);
    if (currentIndex != index) {
        comic->setIndex(index);
        previousIndex = currentIndex;
        currentIndex = index;
    }
    if (isWebtoonActive()) {
        // The page the reader asked for may be in the middle of a run: land on
        // the slice that shows its first row instead of the top of the run.
        currentSliceIndex = wantedSlice;
        sampleWebtoonJoins();
        sampleWebtoonContent();
    }
    resetDoublePageNavigation();
    if (moved) {
        update();
        emit pageChanged(currentIndex);
    }
}

void Render::goToLastPage()
{
    clearPendingWebtoonPosition();
    if (!hasLoadedComic() || numPages() == 0) {
        return;
    }

    const int lastPage = static_cast<int>(numPages()) - 1;
    if (!doublePage || !doublePageLayoutIsReady()) {
        goTo(lastPage);
        return;
    }

    moveToDoublePageView(doublePageNavigator.last());
}

void Render::goToSourceRow(int sourcePage, int row)
{
    if (!isWebtoonActive()) {
        goTo(sourcePage);
        return;
    }
    goToSlice(sourcePage, webtoonSliceForRow(sourcePage, row));
}

void Render::goToSlice(int sourcePage, int slice)
{
    clearPendingWebtoonPosition();
    if (!isWebtoonActive()) {
        goTo(sourcePage);
        return;
    }

    sourcePage = qBound(0, sourcePage, qMax(0, totalSourcePages() - 1));
    // A virtual page may point at a file page the sweep has not cut yet. Ask for
    // it first; the rebuild lands on the slice that shows the page once its
    // window is measured, and until then the page is whole and this lands on 0.
    focusWebtoonPage(sourcePage);
    slice = qBound(0, slice, sliceCountOf(sourcePage) - 1);

    const bool moved = sourcePage != currentIndex || slice != currentSliceIndex;
    if (sourcePage != currentIndex) {
        comic->setIndex(sourcePage);
        previousIndex = currentIndex;
        currentIndex = sourcePage;
    }
    currentSliceIndex = slice;
    if (moved) {
        update();
        emit pageChanged(currentIndex);
    }
    sampleWebtoonJoins();
    sampleWebtoonContent();

    resetDoublePageNavigation();
}

void Render::rotateRight()
{
    imageRotation = (imageRotation + 90) % 360;
    updateAllPageShapes();
    resetDoublePageNavigation();
    reload();
}
void Render::rotateLeft()
{
    if (imageRotation == 0)
        imageRotation = 270;
    else
        imageRotation = imageRotation - 90;
    updateAllPageShapes();
    resetDoublePageNavigation();
    reload();
}

// a clean state: the current page starts a view, nothing seen before is kept
void Render::resetDoublePageNavigation()
{
    doublePageNavigator.layout().setCoverIsSinglePage(coverIsSinglePageSetting());
    doublePageNavigator.reset(currentIndex);
}

void Render::updateDoublePageSettings()
{
    if (coverIsSinglePageSetting() == doublePageNavigator.layout().coverIsSinglePage()) {
        return;
    }

    resetDoublePageNavigation();
    if (comic != nullptr && doublePage) {
        update();
    }
}

// the view shown for the current page, the page is alone if the layout pairs it with the previous one
DoublePageLayout::View Render::currentDoublePageView() const
{
    return doublePageNavigator.viewFor(currentIndex);
}

bool Render::doublePageLayoutIsReady()
{
    const int layoutPages = doublePageNavigator.layout().numPages();
    return comic != nullptr && layoutPages > 0 && layoutPages == static_cast<int>(numPages());
}

void Render::readPageSize(int page)
{
    if (page < 0 || page >= pageSizes.size() || comic == nullptr || page >= comic->getRawData()->size()) {
        return;
    }

    pageSizes[page] = imageSizeFromData(comic->getRawData()->at(page));
    updatePageShape(page);
}

// the shape of a page as it is seen on screen
DoublePageLayout::PageShape Render::pageShapeOnScreen(int page) const
{
    if (failedPages[page]) {
        return DoublePageLayout::PageShape::Portrait;
    }
    if (!pageSizes[page].isValid()) {
        return DoublePageLayout::PageShape::Unknown;
    }

    QSize size = pageSizes[page];
    if (imageRotation == 90 || imageRotation == 270) {
        size.transpose();
    }
    // only pages taller than wide are paired
    return size.height() > size.width() ? DoublePageLayout::PageShape::Portrait : DoublePageLayout::PageShape::Wide;
}

void Render::updatePageShape(int page)
{
    if (page < 0 || page >= pageSizes.size()) {
        return;
    }

    // the view the user sees (or comes from) never changes when new page sizes are known
    doublePageNavigator.setPageShape(page, pageShapeOnScreen(page));
}

// for a rotation, the caller starts a clean navigation after it, so no view is kept
void Render::updateAllPageShapes()
{
    for (int page = 0; page < pageSizes.size(); ++page) {
        doublePageNavigator.layout().setPageShape(page, pageShapeOnScreen(page));
    }
}

void Render::refreshDoublePageView(const DoublePageLayout::View &viewBefore)
{
    if (!doublePage || !doublePageLayoutIsReady()) {
        return;
    }

    if (doublePageNavigator.hasPendingPageTurn()) {
        const int page = doublePageNavigator.resolve(currentIndex);
        if (page != currentIndex) {
            moveToDoublePageView(page);
            return;
        }
    }

    // e.g. the second page of a pending pair is wide, the first page is now shown alone
    if (currentDoublePageView() != viewBefore) {
        update();
    }
}

void Render::moveToDoublePageView(int page)
{
    if (page == currentIndex) {
        update();
        return;
    }

    comic->setIndex(page);
    previousIndex = currentIndex;
    currentIndex = page;
    update();
    emit pageChanged(currentIndex);
}

void Render::nextDoublePageView()
{
    if (!hasLoadedComic() || !doublePageLayoutIsReady()) {
        return;
    }

    const int page = doublePageNavigator.next(currentIndex);
    if (page < 0) {
        // the view only stays put when it is already the last one
        emit isLast();
        return;
    }
    moveToDoublePageView(page);
}

void Render::previousDoublePageView()
{
    if (!hasLoadedComic() || !doublePageLayoutIsReady()) {
        return;
    }

    const int page = doublePageNavigator.previous(currentIndex);
    if (page < 0) {
        emit isCover();
        return;
    }
    moveToDoublePageView(page);
}

// Actualiza el buffer, añadiendo las imágenes (vacías) necesarias para su posterior renderizado y
// eliminado aquellas que ya no sean necesarias. También libera los hilos (no estoy seguro de que sea responsabilidad suya)
// Calcula el número de nuevas páginas que hay que buferear y si debe hacerlo por la izquierda o la derecha (según sea el sentido de la lectura)
void Render::updateBuffer()
{
    int windowSize = currentIndex - previousIndex;

    if (windowSize > 0) // add pages to right pages and remove on the left
    {
        windowSize = qMin(windowSize, buffer.size());
        for (int i = 0; i < windowSize; i++) {
            // renders
            PageRender *pr = pageRenders.front();
            pageRenders.pop_front();
            if (pr != nullptr) {
                if (pr->wait())
                    delete pr;
            }
            pageRenders.push_back(0);

            // images

            if (buffer.front() != 0)
                delete buffer.front();
            buffer.pop_front();
            buffer.push_back(new QImage());
        }
    } else // add pages to left pages and remove on the right
    {
        if (windowSize < 0) {
            windowSize = -windowSize;
            windowSize = qMin(windowSize, buffer.size());
            for (int i = 0; i < windowSize; i++) {
                // renders
                PageRender *pr = pageRenders.back();
                pageRenders.pop_back();
                if (pr != nullptr) {
                    if (pr->wait())
                        delete pr;
                }
                pageRenders.push_front(0);

                // images
                buffer.push_front(new QImage());
                QImage *p = buffer.back();
                if (p != nullptr)
                    delete p;
                buffer.pop_back();
            }
        }
    }
    previousIndex = currentIndex;
}

void Render::fillBuffer()
{
    if (pagesReady.size() < 1) {
        return;
    }

    const int pageCount = totalSourcePages();

    auto startRender = [this](int sourcePage, int slice) {
        const QVector<Webtoon::Slice> bands = displaySliceBandsOf(sourcePage, slice);
        const int offset = sourcePage - currentIndex;
        PageRender *renderer = new PageRender(this, sourcePage, slice, rawDataForPage(sourcePage),
                                              buffer[currentPageBufferedIndex + offset], imageRotation, filters, bands, sliceTransform(sourcePage, slice));
        pageRenders[currentPageBufferedIndex + offset] = renderer;
        connect(renderer, &PageRender::pageReady, this, &Render::prepareAvailablePage);
        renderer->start();
    };

    // A provisional table changes its cut as pages are measured, so the next
    // page's slice index is not known yet: only the page on screen is rendered.
    if (isWebtoonProvisionalView()) {
        return;
    }
    for (int i = 1; i <= qMax(numLeftPages, numRightPages); i++) {
        if ((currentIndex + i < pageCount) &&
            pageVisible(currentIndex + i) &&
            pageRenders[currentPageBufferedIndex + i] == 0 &&
            buffer[currentPageBufferedIndex + i]->isNull() &&
            i <= numRightPages &&
            pageIsReady(currentIndex + i)) // preload next pages
        {
            startRender(currentIndex + i, 0);
        }

        if ((currentIndex - i >= 0) &&
            pageVisible(currentIndex - i) &&
            pageRenders[currentPageBufferedIndex - i] == 0 &&
            buffer[currentPageBufferedIndex - i]->isNull() &&
            i <= numLeftPages &&
            pageIsReady(currentIndex - i)) // preload previous pages
        {
            // Coming back over a page lands on its last slice.
            startRender(currentIndex - i, sliceCountOf(currentIndex - i) - 1);
        }
    }
}

// Método que debe ser llamado cada vez que la estructura del buffer se vuelve inconsistente con el modo de lectura actual.
// se terminan todos los hilos en ejecución y se libera la memoria (de hilos e imágenes)
void Render::invalidate()
{
    for (int i = 0; i < pageRenders.size(); i++) {
        if (pageRenders[i] != 0) {
            pageRenders[i]->wait();
            delete pageRenders[i];
            pageRenders[i] = 0;
        }
    }

    for (int i = 0; i < buffer.size(); i++) {
        delete buffer[i];
        buffer[i] = new QImage();
    }
}

void Render::setBufferRadius(int radius)
{
    // The reader looks two pages back to tell whether the previous one is a double page
    // (previousPageIsDoublePage), so a radius of one would read before the start of the
    // buffer. Two is the smallest size the rest of the render assumes.
    radius = qBound(2, radius, 16);
    if (radius == numLeftPages && radius == numRightPages) {
        return;
    }

    // Every PageRender owns one slot and writes into it, so they all have to be gone before
    // the lists take another size.
    for (int i = 0; i < pageRenders.size(); i++) {
        if (pageRenders[i] != nullptr) {
            pageRenders[i]->wait();
            delete pageRenders[i];
            pageRenders[i] = nullptr;
        }
    }
    pageRenders.clear();

    for (QImage *image : std::as_const(buffer)) {
        delete image;
    }
    buffer.clear();

    numLeftPages = radius;
    numRightPages = radius;
    currentPageBufferedIndex = numLeftPages;
    previousIndex = currentIndex;

    const int size = numLeftPages + numRightPages + 1;
    for (int i = 0; i < size; i++) {
        buffer.push_back(new QImage());
        pageRenders.push_back(nullptr);
    }

    if (comic != nullptr) {
        update();
    }
}

void Render::releaseComic()
{
    loadedComic = false;
    invalidate();

    if (comic != nullptr) {
        comic->invalidate();
        comic->disconnect();
        // Dispatch pending events to guard against race conditons
        QCoreApplication::sendPostedEvents(this);
        // The deletion is what closes the archive, so it has to be done before the caller
        // tries to remove the file.
        deleteComicObject(comic);
        comic = nullptr;
    }

    pagesEmited.clear();

    // spread-join: the scan belongs to the comic that was just let go. Its
    // prefix goes to storage first; the in-memory verdicts are already there.
    saveSpreadScanState(true);
    resetSpreadData();
    spreadOverrides.clear();
    storedSpreadState = SpreadJoin::ScanState();
    hasStoredSpreadState = false;
    // webtoon: keep what was measured of this book, so opening it again does not
    // have to read it; then forget it.
    saveWebtoonState();
    webtoonArchiveSolidValue = ArchiveSolid::Unknown;
    resetWebtoonData();
}

void Render::doublePageSwitch()
{
    doublePage = !doublePage;
    // spread-join: the manual double page offset only exists in double page
    // mode. Leaving it lets the automatic grouping and the reader's verdicts
    // draw again; entering it again starts from the automatic grouping too.
    spreadJoinSuspended = false;
    resetDoublePageNavigation();
    // spread-join: the grouping is only needed in double page mode, and the scan
    // only runs there.
    rebuildSpreadUnits();
    requestSpreadScan();
    if (comic) {
        // invalidate();
        update();
    }
}

void Render::setManga(bool manga)
{
    doubleMangaPage = manga;
    if (comic && doublePage) {
        // invalidate();
        update();
    }
}

void Render::doubleMangaPageSwitch()
{
    doubleMangaPage = !doubleMangaPage;
    if (comic && doublePage) {
        // invalidate();
        update();
    }
}

QString Render::getCurrentPagesInformation()
{
    const int pageCount = totalSourcePages();
    if (!visiblePages.isEmpty()) {
        // The preview counts what the reader can reach, and names the file pages
        // in parentheses, the way the sliced webtoon already does.
        const int visibleCount = visiblePageCount();
        const int number = visiblePageNumber(currentIndex);
        QString s = number >= 0 ? QString::number(number + 1) : QStringLiteral("?");
        if (doublePage && currentPageIsDoublePage()) {
            const int second = visiblePageNumber(currentIndex + 1);
            if (second >= 0) {
                s += QLatin1Char('-') + QString::number(second + 1);
            }
        }
        return s + QLatin1Char('/') + QString::number(visibleCount) + QStringLiteral(" (") + QString::number(pageCount) + QLatin1Char(')');
    }
    if (isWebtoonActive()) {
        // The virtual numbering is published while the book is measured: it
        // counts the pages already cut and one page for each page still waiting,
        // so the reader can count, jump and place a bookmark from the start. The
        // file page count follows in parentheses.
        const int virtualPage = virtualPageOf(currentIndex, currentSliceIndex);
        if (virtualPage >= 0) {
            const QString total = (webtoonComplete && webtoonJoinsComplete() && webtoonContentComplete() && !webtoonCutPending)
                    ? QString::number(webtoonVirtualTotal)
                    : "≈" + QString::number(webtoonVirtualTotal);
            return QString::number(virtualPage + 1) + "/" + total + " (" + QString::number(pageCount) + ")";
        }
        // The tables are not there yet: the reader counts file pages.
        return QString::number(currentIndex + 1) + "/" + QString::number(pageCount);
    }

    QString s = QString::number(shownSinglePage() + 1);
    if (doublePage && (currentIndex + 1 < pageCount)) {
        if (currentPageIsDoublePage()) {
            if (doubleMangaPage)
                s = QString::number(currentIndex + 2) + "-" + s;
            else
                s += "-" + QString::number(currentIndex + 2);
        }
    } else if (currentPairIsJoinedSpread() && currentIndex + 1 < pageCount) {
        // spread-join: single page mode shows the two source pages of a joined
        // spread, so the label has to say both.
        s += "-" + QString::number(currentIndex + 2);
    }
    s += "/" + QString::number(pageCount);
    return s;
}

void Render::setBookmark(int page)
{
    // A bookmark belongs to the file page, so it still means the same thing when
    // the slicing is turned off or the aspect ratio changes. The stored image is
    // the band of the page the reader was looking at, not the whole strip.
    int top = -1;
    int bottom = -1;
    if (page == currentIndex) {
        // A slice can cross the seam between two joined pages: the bookmark is
        // the page the visible band starts on.
        const QVector<Webtoon::Slice> bands = sliceBandsOf(currentIndex, currentSliceIndex);
        if (!bands.isEmpty()) {
            page = bands.first().sourcePage;
            top = bands.first().top;
            bottom = bands.first().bottom;
        }
    }
    comic->setBookmark(page, top, bottom);
}

void Render::removeBookmark(int page)
{
    comic->removeBookmark(page);
}

//-----------------------------------------------------------------------------
// webtoon: slicing
//-----------------------------------------------------------------------------

void Render::resetWebtoonData(bool keepMarks)
{
    if (webtoonScanner != nullptr) {
        webtoonScanner->reset();
    }
    webtoonDetected = false;
    webtoonDetectionDone = false;
    webtoonComplete = false;
    webtoonMeasurementOriginValue = Webtoon::MeasurementOrigin::Fresh;
    currentSliceIndex = 0;
    // A band the reader was looking at belongs to the book that is going away.
    webtoonPeeking = false;
    webtoonPeekSlice = Webtoon::Slice();
    webtoonPeekImage = QImage();
    webtoonShapes.clear();
    webtoonSeams.clear();
    // The seams of this book are not the seams of the next one, and a stale pair
    // that reads as "changed" would re-cut a run for nothing.
    webtoonEffectiveSeams.clear();
    webtoonCutSeams.clear();
    webtoonPublishedSeams.clear();
    webtoonSeamRequested.clear();
    webtoonSeamForeground.clear();
    webtoonSeamPrescan.clear();
    webtoonScanPage = -1;
    webtoonShapesMeasured = 0;
    webtoonPairsPending = 0;
    webtoonSeamsAsked = 0;
    webtoonBands.clear();
    webtoonGaps.clear();
    webtoonAuditGaps.clear();
    webtoonQuiet.clear();
    webtoonInk.clear();
    webtoonInkBins.clear();
    webtoonFrameInk.clear();
    webtoonBorderRows.clear();
    webtoonInkScale.clear();
    webtoonDominant.clear();
    webtoonDominantPair.clear();
    webtoonNeutral.clear();
    webtoonStructure.clear();
    webtoonPaper.clear();
    webtoonFill.clear();
    webtoonTone.clear();
    webtoonToneShare.clear();
    webtoonContentMeasured.clear();
    webtoonContentRequested.clear();
    webtoonContentForeground.clear();
    webtoonContentPrescan.clear();
    // The pages read on demand belong to the comic that was open: a reload reads
    // them again.
    {
        QWriteLocker locker(&webtoonLoadedLock);
        webtoonLoadedPages.clear();
    }
    webtoonPageLoadPending.clear();
    webtoonFailedSlices.clear();
    webtoonBackground.clear();
    webtoonBackgroundCandidates.clear();
    webtoonBackgroundAsked = false;
    // A re-measure of the same book keeps the reader's marks: the rows name the
    // drawing, and the drawing did not move. Opening another book clears them.
    if (!keepMarks) {
        webtoonRotations.clear();
        webtoonUserMarks = Webtoon::UserMarks();
        webtoonManualJoins.clear();
        webtoonSeamOverrides.clear();
    }
    // A reset starts from what is on disk: the layer is being re-read or
    // dropped, so nothing is pending.
    webtoonMarksDirty = false;
    webtoonContentCursor = 0;
    webtoonSweepPages.clear();
    webtoonSeamGivenUp.clear();
    webtoonMeasureLog.reset();
    webtoonUnloggedPages.clear();
    webtoonUnloggedSeams.clear();
    webtoonSeamSweepProgressAt = 0;
    webtoonContentSweepProgressAt = 0;
    webtoonSeamStalls.clear();
    webtoonSweepWorkDone = 0;
    webtoonSweepRateAt = 0;
    webtoonSweepRateWorkAt = 0;
    webtoonSweepRate = 0.0;
    // The reader's switch is a preference; the editor's suspension only lasts as
    // long as the session that asked for it.
    webtoonSweepPausedByReader = Configuration::getConfiguration().getWebtoonSweepPaused();
    webtoonSweepSuspendedByEditor = false;
    webtoonSweepHoldUntil = 0;
    webtoonSweepKickScheduled = false;
    noteWebtoonStateChanged();
    webtoonSliceCounts.clear();
    webtoonRunFirst.clear();
    webtoonRunLast.clear();
    webtoonRunSlices.clear();
    webtoonRunAutomatic.clear();
    webtoonRunOrigins.clear();
    webtoonRunRejections.clear();
    webtoonRunWindowRow.clear();
    webtoonRunTableLast.clear();
    webtoonRunDirty.clear();
    webtoonRunRecutFromStart.clear();
    webtoonTableAdopted = false;
    webtoonTableMeasurementAsked = false;
    webtoonRebuildPending = false;
    webtoonSweepCursor = 0;
    webtoonSweepPair = -1;
    webtoonVirtualPrefix.clear();
    webtoonVirtualTotal = 0;
    clearWebtoonProvisional();
    {
        // A page worker may be reading the decoded page cache. `mutex` first,
        // like the worker's own path, then the cache's lock.
        QMutexLocker locker(&mutex);
        QMutexLocker decodedLocker(&decodedPagesMutex);
        decodedPages.clear();
        decodedPageOrder.clear();
        decodedPageBytes = 0;
    }
}

void Render::resetWebtoonSlicingData()
{
    // The classification and everything measured about the pages stay: turning
    // the slicing switch off must not make the reader classify or measure the
    // book again.
    currentSliceIndex = 0;
    webtoonSliceCounts.clear();
    webtoonRunFirst.clear();
    webtoonRunLast.clear();
    webtoonRunSlices.clear();
    webtoonRunAutomatic.clear();
    webtoonRunOrigins.clear();
    webtoonRunRejections.clear();
    webtoonRunWindowRow.clear();
    webtoonRunTableLast.clear();
    webtoonRunDirty.clear();
    webtoonRunRecutFromStart.clear();
    webtoonTableAdopted = false;
    webtoonTableMeasurementAsked = false;
    webtoonRebuildPending = false;
    webtoonVirtualPrefix.clear();
    webtoonVirtualTotal = 0;
    clearWebtoonProvisional();
}

void Render::prepareWebtoonSlicingTables()
{
    const int pageCount = webtoonShapes.size();
    // Keep whatever was already measured; only the tables have to match the
    // book. Resizing is a no-op when the switch is turned back on.
    webtoonBands.resize(pageCount);
    webtoonGaps.resize(pageCount);
    webtoonAuditGaps.resize(pageCount);
    webtoonQuiet.resize(pageCount);
    webtoonInk.resize(pageCount);
    webtoonInkBins.resize(pageCount);
    webtoonFrameInk.resize(pageCount);
    webtoonBorderRows.resize(pageCount);
    webtoonInkScale.resize(pageCount);
    webtoonDominant.resize(pageCount);
    webtoonDominantPair.resize(pageCount);
    webtoonNeutral.resize(pageCount);
    webtoonBalloons.resize(pageCount);
    webtoonTextLines.resize(pageCount);
    webtoonStructure.resize(pageCount);
    webtoonPaper.resize(pageCount);
    webtoonFill.resize(pageCount);
    webtoonTone.resize(pageCount);
    webtoonToneShare.resize(pageCount);
    webtoonContentMeasured.resize(pageCount);
    if (webtoonContentRequested.size() != pageCount) {
        webtoonContentRequested = QVector<bool>(pageCount, false);
    }
    if (webtoonContentForeground.size() != pageCount) {
        webtoonContentForeground = QVector<bool>(pageCount, false);
    }
    if (webtoonContentPrescan.size() != pageCount) {
        webtoonContentPrescan = QVector<bool>(pageCount, false);
    }
    webtoonSliceCounts = QVector<int>(pageCount, 1);
    webtoonRunFirst.resize(pageCount);
    webtoonRunLast.resize(pageCount);
    for (int page = 0; page < pageCount; ++page) {
        webtoonRunFirst[page] = page;
        webtoonRunLast[page] = page;
    }
    webtoonRunSlices = QVector<QVector<Webtoon::BandedSlice>>(pageCount);
    webtoonRunAutomatic = QVector<QVector<Webtoon::BandedSlice>>(pageCount);
    webtoonRunAutomaticOrigins = QVector<QVector<Webtoon::SliceOrigin>>(pageCount);
    webtoonRunOrigins = QVector<QVector<Webtoon::SliceOrigin>>(pageCount);
    webtoonRunRejections = QVector<QVector<Webtoon::RejectedCut>>(pageCount);
    webtoonRunWindowRow = QVector<int>(pageCount, 0);
    webtoonRunTableLast = QVector<int>(pageCount, -1);
    webtoonRunDirty = QVector<bool>(pageCount, false);
    webtoonRunRecutFromStart.clear();
    webtoonAllRunsDirty = true;
    webtoonRebuildPending = false;
    webtoonCutPending = false;
    clearWebtoonProvisional();
}

void Render::setWebtoonViewWindowPages(int pages)
{
    pages = qBound(0, pages, 20);
    if (pages == webtoonViewWindowPages) {
        return;
    }
    webtoonViewWindowPages = pages;
    if (!hasLoadedComic() || !webtoonDetected) {
        return;
    }
    scheduleWebtoonRebuild();
}

void Render::clearWebtoonProvisional()
{
    webtoonProvisionalSlices.clear();
    webtoonProvisionalOrigins.clear();
    webtoonProvisionalStart = -1;
    webtoonProvisionalLast = -1;
}

void Render::rebuildWebtoonProvisional()
{
    clearWebtoonProvisional();
    if (!webtoonDetected || !webtoonSlicingEnabled || webtoonViewWindowPages <= 0 || !isWebtoonActive() ||
        webtoonShapes.isEmpty() || currentIndex < 0 || currentIndex >= webtoonShapes.size()) {
        return;
    }
    const int start = currentIndex;
    if (webtoonPageIsCut(start)) {
        return;
    }
    const int pageCount = webtoonShapes.size();
    const int lastPage = qMin(pageCount - 1, start + webtoonViewWindowPages);
    const Webtoon::SliceSettings settings = webtoonSliceSettings();
    const QVector<QPoint> noForcedSplits;

    QVector<Webtoon::BandedSlice> slices;
    QVector<Webtoon::SliceOrigin> origins;

    const auto pageAtRow = [this, start, pageCount](int at) {
        int top = 0;
        for (int page = start; page < pageCount; ++page) {
            const int height = webtoonShapes.at(page).height;
            if (height <= 0) {
                continue;
            }
            if (at < top + height) {
                return page;
            }
            top += height;
        }
        return pageCount;
    };
    const auto hasContentBelow = [this, start](int at, int fromPage, int toPage) {
        int top = webtoonRowOfPage(start, fromPage);
        for (int page = fromPage; page <= toPage; ++page) {
            const int height = webtoonShapes.at(page).height;
            const int from = qMax(at, top);
            const int to = top + height;
            if (to > from) {
                int outside = to - from;
                for (const Webtoon::Gap &gap : webtoonGaps.value(page)) {
                    outside -= qMax(0, qMin(to, top + gap.bottom) - qMax(from, top + gap.top));
                }
                if (outside > 0) {
                    return true;
                }
            }
            top = to;
        }
        return false;
    };

    int row = 0;
    int cutPage = start;
    while (cutPage >= start && cutPage <= lastPage) {
        if (!webtoonContentMeasured.value(cutPage, false)) {
            break;
        }
        // The page below is the end of this page's window; a seam that is not
        // measured yet would be treated as a break, and the provisional table
        // would cut where the machine has not answered. Wait for the foreground
        // window instead.
        if (cutPage + 1 < pageCount) {
            if (!webtoonContentMeasured.value(cutPage + 1, false)) {
                break;
            }
            if (webtoonEffectiveSeams.value(cutPage, -1) < 0) {
                break;
            }
        }
        if (cutPage > start && webtoonEffectiveSeams.value(cutPage - 1, -1) < 0) {
            break;
        }
        if (row > 0 && !hasContentBelow(row, cutPage, qMin(lastPage, cutPage + 1))) {
            break;
        }
        const bool hasContext = cutPage > start;
        const int first = hasContext ? cutPage - 1 : cutPage;
        const int last = qMin(pageCount - 1, cutPage + 1);

        QVector<Webtoon::PageArtwork> artwork(qMax(0, last + 1));
        for (int page = first; page <= last; ++page) {
            artwork[page].balloons = webtoonBalloons.value(page);
            artwork[page].textLines = webtoonTextLines.value(page);
            artwork[page].structure = webtoonStructure.value(page);
            artwork[page].paper = webtoonPaper.value(page);
            artwork[page].fill = webtoonFill.value(page);
            artwork[page].dominant = webtoonDominant.value(page);
            artwork[page].neutral = webtoonNeutral.value(page);
            artwork[page].tone = webtoonTone.value(page, 0);
            artwork[page].toneShare = webtoonToneShare.value(page);
            artwork[page].frameInk = webtoonFrameInk.value(page);
        }

        QVector<Webtoon::SliceOrigin> cutOrigins;
        QVector<Webtoon::RejectedCut> cutRejections;
        const int base = webtoonRowOfPage(start, first);
        const int startRow = qMax(0, row - base);
        // The provisional table ignores the seam above the page it starts on
        // (it is not known or is continuous): this is a display-only guess,
        // replaced by the formal table as soon as that reaches the page.
        const QVector<Webtoon::BandedSlice> cut = Webtoon::sliceRun(
                webtoonSizes, webtoonGaps, webtoonQuiet, webtoonDominant, webtoonDominantPair, webtoonNeutral,
                webtoonEffectiveSeams, noForcedSplits, first, last, startRow, settings, &cutOrigins,
                &cutRejections, artwork, webtoonAuditGaps, nullptr, webtoonInk, webtoonInkScale);
        if (cut.isEmpty()) {
            break;
        }
        const Webtoon::BandedSlice automatic = cut.first();
        if (automatic.bands.isEmpty()) {
            break;
        }
        const int autoBottom = webtoonRowOfPage(start, automatic.bands.last().sourcePage) +
                automatic.bands.last().bottom;
        if (autoBottom <= row) {
            break;
        }
        appendWebtoonAutomaticSlice(start, automatic, cutOrigins.value(0), &slices, &origins);
        row = autoBottom;
        cutPage = pageAtRow(row);
    }

    if (slices.isEmpty()) {
        return;
    }
    webtoonProvisionalStart = start;
    webtoonProvisionalLast = int(slices.last().bands.last().sourcePage);
    webtoonProvisionalSlices = std::move(slices);
    webtoonProvisionalOrigins = std::move(origins);
}

void Render::setWebtoonSlicingEnabled(bool enabled)
{
    if (webtoonSlicingEnabled == enabled) {
        return;
    }
    webtoonSlicingEnabled = enabled;

    if (!hasLoadedComic()) {
        emit webtoonSlicingChanged();
        return;
    }

    if (!webtoonDetectionDone) {
        // The classification is already running. Turning slicing on also starts
        // the content measurement it needs; turning it off simply leaves the
        // analysis alone.
        if (enabled) {
            startWebtoonAnalysis();
        }
    } else if (webtoonDetected) {
        if (enabled) {
            // Everything measured about the book is still here; only the slice
            // table has to be built again.
            prepareWebtoonSlicingTables();
            rebuildWebtoonSlices();
            const bool restored = applyPendingWebtoonPosition();
            invalidate();
            update();
            sampleWebtoonJoins();
            sampleWebtoonContent();
            saveWebtoonState();
            if (restored) {
                emit pageChanged(currentIndex);
            }
        } else {
            resetWebtoonSlicingData();
        }
        resetDoublePageNavigation();
    }

    if (!webtoonDetected) {
        // A page manga is the only kind that is grouped into spreads. Turning
        // slicing off has to bring that grouping back; a stored scan is adopted
        // without measuring anything.
        startSpreadAnalysis();
    }

    if (!enabled) {
        resetDoublePageNavigation();
        invalidate();
        update();
        emit numPages(numPages());
        emit pageChanged(currentIndex);
    }

    emit webtoonSlicingChanged();
}

void Render::setWebtoonMinPanelAspect(qreal aspect)
{
    aspect = qBound(0.0, aspect, 1.0);
    if (qAbs(aspect - webtoonMinPanelAspect) < 0.0005) {
        return;
    }
    webtoonMinPanelAspect = aspect;
    refreshWebtoonPageRule();
}

void Render::setWebtoonBandDrift(int drift)
{
    drift = qBound(0, drift, 64);
    if (drift == webtoonBandDrift) {
        return;
    }
    webtoonBandDrift = drift;
    if (!hasLoadedComic() || !webtoonDetected || webtoonShapes.isEmpty()) {
        return;
    }

    // The drift decides which stored bands are gaps, not just how they are cut,
    // so the gaps are rebuilt before the slices. The page on screen keeps the
    // drawing it shows, as with every other rule change.
    const QVector<Webtoon::Slice> before = displaySliceBandsOf(currentIndex, currentSliceIndex);
    const int anchorPage = before.isEmpty() ? currentIndex : before.first().sourcePage;
    const int anchorRow = before.isEmpty() ? 0 : before.first().top;
    recomputeAllWebtoonGaps();
    evaluateWebtoonBackground();
    invalidateWebtoonRuns();
    rebuildWebtoonSlices();
    rebuildWebtoonSlices();
    rebuildWebtoonProvisional();
    anchorWebtoonToRow(anchorPage, anchorRow);
    invalidate();
    update();
    emit webtoonSlicingChanged();
}

void Render::setWebtoonWidthTolerance(int percent)
{
    percent = qBound(0, percent, 10);
    if (percent == webtoonWidthTolerance) {
        return;
    }
    webtoonWidthTolerance = percent;
    refreshWebtoonPageRule();
}

void Render::setWebtoonGapMode(Webtoon::GapMode mode)
{
    if (mode == webtoonGapMode) {
        return;
    }
    webtoonGapMode = mode;
    refreshWebtoonPageRule();
}

void Render::setWebtoonGapMarginMode(Webtoon::GapMarginMode mode)
{
    if (mode == webtoonGapMarginMode) {
        return;
    }
    webtoonGapMarginMode = mode;
    refreshWebtoonPageRule();
}

void Render::setWebtoonGapMarginPixels(int pixels)
{
    pixels = qBound(0, pixels, 100);
    if (pixels == webtoonGapMarginPixels) {
        return;
    }
    webtoonGapMarginPixels = pixels;
    if (webtoonGapMarginMode == Webtoon::GapMarginMode::Fixed) {
        refreshWebtoonPageRule();
    }
}

void Render::setWebtoonGapMarginPercent(qreal percent)
{
    percent = qBound(0.0, percent, 10.0);
    if (qAbs(percent - webtoonGapMarginPercent) < 0.0005) {
        return;
    }
    webtoonGapMarginPercent = percent;
    if (webtoonGapMarginMode == Webtoon::GapMarginMode::Percent) {
        refreshWebtoonPageRule();
    }
}

void Render::setWebtoonPageAspect(qreal aspect)
{
    aspect = qBound(0.0, aspect, 4.0);
    if (qAbs(aspect - webtoonPageAspect) < 0.0005) {
        return;
    }
    webtoonPageAspect = aspect;
    refreshWebtoonPageRule();
}

void Render::setWebtoonBackgroundKeepList(const QVector<Webtoon::BackgroundColor> &keep)
{
    bool changed = keep.size() != webtoonBackground.size();
    for (int index = 0; !changed && index < keep.size(); ++index) {
        const Webtoon::BackgroundColor &mine = webtoonBackground.at(index);
        const Webtoon::BackgroundColor &theirs = keep.at(index);
        changed = mine.red != theirs.red || mine.green != theirs.green || mine.blue != theirs.blue ||
                mine.tolerance != theirs.tolerance;
    }
    webtoonBackground = keep;

    if (webtoonDetected && webtoonSlicingEnabled && !webtoonShapes.isEmpty()) {
        applyWebtoonBackground();
    }
    if (changed) {
        emit webtoonBackgroundChanged();
    }
}

void Render::markWebtoonBackgroundAsked()
{
    if (webtoonBackgroundAsked) {
        return;
    }
    webtoonBackgroundAsked = true;
    saveWebtoonState();
}

void Render::applyWebtoonBackground()
{
    if (!hasLoadedComic() || webtoonShapes.isEmpty()) {
        return;
    }

    const QVector<Webtoon::Slice> before = displaySliceBandsOf(currentIndex, currentSliceIndex);
    const int anchorPage = before.isEmpty() ? currentIndex : before.first().sourcePage;
    const int anchorRow = before.isEmpty() ? 0 : before.first().top;

    recomputeAllWebtoonGaps();
    invalidateWebtoonRuns();
    rebuildWebtoonSlices();
    rebuildWebtoonSlices();
    rebuildWebtoonProvisional();
    if (webtoonDetected) {
        anchorWebtoonToRow(anchorPage, anchorRow);
    }
    invalidate();
    update();
    saveWebtoonState();
    emit pageChanged(currentIndex);
    emit webtoonSlicingChanged();
    sampleWebtoonContent();
}

void Render::evaluateWebtoonBackground()
{
    if (!webtoonDetected || webtoonShapes.isEmpty() || webtoonBands.isEmpty()) {
        return;
    }

    // The list is always recomputed from what has been measured so far, so the
    // window names the colours of the book as it is now. Nothing is adopted
    // automatically: the bands are compressed by default, and the list is only
    // the exception the reader may add.
    webtoonBackgroundCandidates = Webtoon::collectBackgroundCandidates(webtoonBands, webtoonBandDrift);
}

void Render::recomputeWebtoonGaps(int page)
{
    if (page < 0 || page >= webtoonGaps.size() || page >= webtoonBands.size() ||
        page >= webtoonShapes.size() || page >= webtoonAuditGaps.size()) {
        return;
    }
    webtoonGaps[page] = Webtoon::gapsOf(webtoonBands.at(page), webtoonShapes.at(page).height,
                                        webtoonBackground, webtoonBandDrift);
    // The same bands read again with the audit budget: only a page that would be
    // left longer than the limit uses them, and only to end the page there.
    webtoonAuditGaps[page] = Webtoon::longPageGapsOf(webtoonBands.at(page), webtoonShapes.at(page).height,
                                                     webtoonBackground);
}

void Render::recomputeAllWebtoonGaps()
{
    for (int page = 0; page < webtoonGaps.size(); ++page) {
        recomputeWebtoonGaps(page);
    }
}

int Render::virtualPageOfSourcePage(int sourcePage) const
{
    if (sourcePage < 0 || sourcePage >= webtoonShapes.size()) {
        return -1;
    }
    const int run = webtoonRunStart(sourcePage);
    if (run < 0) {
        return -1;
    }
    int base = 0;
    for (int page = 0; page < run && page < webtoonSliceCounts.size(); ++page) {
        base += qMax(0, webtoonSliceCounts.at(page));
    }
    const QVector<Webtoon::BandedSlice> &slices = webtoonRunSlices.value(run);
    for (int index = 0; index < slices.size(); ++index) {
        for (const Webtoon::Slice &band : slices.at(index).bands) {
            if (band.sourcePage == sourcePage) {
                return base + index;
            }
        }
    }
    return -1;
}

void Render::refreshWebtoonPageRule()
{
    if (!hasLoadedComic() || !webtoonSlicingEnabled) {
        return;
    }

    // Like the retired aspect ratio, these only change the cut points: the
    // measurement stays valid and nothing is read again.
    if (webtoonDetectionDone && !webtoonShapes.isEmpty()) {
        // The page on screen changes identity with the table: keep the drawing
        // (page and row) it shows, not its index.
        const QVector<Webtoon::Slice> before = displaySliceBandsOf(currentIndex, currentSliceIndex);
        const int anchorPage = before.isEmpty() ? currentIndex : before.first().sourcePage;
        const int anchorRow = before.isEmpty() ? 0 : before.first().top;
        invalidateWebtoonRuns();
        rebuildWebtoonSlices();
        rebuildWebtoonProvisional();
        if (webtoonDetected) {
            anchorWebtoonToRow(anchorPage, anchorRow);
        }
        invalidate();
        update();
        saveWebtoonState();
        emit pageChanged(currentIndex);
    } else {
        startWebtoonAnalysis();
    }
    emit webtoonSlicingChanged();
}

int Render::virtualPageHeightOf(int sourcePage, int slice) const
{
    const QVector<Webtoon::Slice> bands = displaySliceBandsOf(sourcePage, slice);
    int height = 0;
    for (const Webtoon::Slice &band : bands) {
        height += band.height();
    }
    return height;
}

bool Render::currentVirtualPageExceedsSourceHeight() const
{
    if (!isWebtoonActive() || webtoonMaxSourceHeightValue <= 0) {
        return false;
    }
    const int height = virtualPageHeightOf(currentIndex, currentSliceIndex);
    return height > webtoonMaxSourceHeightValue;
}

bool Render::editWebtoonUserMarks(const std::function<void(Webtoon::UserMarks *)> &edit, int page, int row,
                                  int anchorRow, int anchorPage)
{
    if (!isWebtoonActive() || !edit || isWebtoonProvisionalView()) {
        return false;
    }

    const Webtoon::UserMarks previous = webtoonUserMarks;
    Webtoon::UserMarks marks = webtoonUserMarks;
    edit(&marks);
    marks = Webtoon::normalizeUserMarks(marks);
    if (marks == webtoonUserMarks) {
        return false;
    }
    dropWebtoonJoinsAcrossShownRows(previous, marks);
    webtoonUserMarks = marks;

    // The reader's marks never change the machine's cut, so the run is not cut
    // again: its automatic pages, which are still there, are turned into the
    // pages the reader reads with the layer as it is now. One page of a long
    // book used to re-cut every page below it; this is a pass over the pages of
    // the run, without the slicer.
    const int run = webtoonRunStart(page);
    if (run >= 0 && run < webtoonRunSlices.size()) {
        rebuildWebtoonRunFromAutomatic(run);
        rebuildWebtoonNumbering();
    }
    // A joined slice is two file pages: the session belongs to the cut it is on,
    // not to the band the pointer landed on (W88, 0042).
    const int anchor = anchorPage >= 0 ? anchorPage : page;
    const QSize size = webtoonSizes.value(anchor);
    const int wanted = anchorRow < 0 ? row : anchorRow;
    anchorWebtoonToRow(anchor, size.isValid() && size.height() > 0 ? qBound(0, wanted, size.height() - 1) : wanted);
    invalidate();
    update();
    // A draft: the layer is written by `saveWebtoonUserMarks` (Ctrl+S, the save
    // and exit button) or when the book is closed, never by an edit.
    if (!webtoonMarksDirty) {
        webtoonMarksDirty = true;
        emit webtoonUserMarksDirtyChanged(true);
    }
    emit pageChanged(currentIndex);
    emit webtoonSlicingChanged();
    return true;
}

void Render::saveWebtoonUserMarks()
{
    saveWebtoonState();
    if (webtoonMarksDirty) {
        webtoonMarksDirty = false;
        emit webtoonUserMarksDirtyChanged(false);
    }
}

namespace {
// The file pages a layer names, from every kind of mark it can hold. A run is
// rebuilt when one of its pages is in here: the marks are applied to the run's
// table, so only the runs the step touched change.
void collectWebtoonLayerPages(const Webtoon::UserMarks &layer, QSet<int> *pages)
{
    for (const Webtoon::UserCut &cut : layer.cuts)
        pages->insert(cut.page);
    for (const Webtoon::UserDiscard &discard : layer.discards)
        pages->insert(discard.page);
    for (const Webtoon::DisabledCut &disabled : layer.disabledCuts)
        pages->insert(disabled.page);
    for (const Webtoon::UserKeep &keep : layer.keeps)
        pages->insert(keep.page);
    for (const Webtoon::UserUnfold &unfold : layer.unfolds)
        pages->insert(unfold.page);
}

// One page's share of a layer, so two layers can be compared page by page. A
// restore only rebuilds the runs of pages whose marks actually differ (W131):
// collecting every page that carries a mark in either layer rebuilt the runs of
// pages the session had never touched.
struct WebtoonPageMarks {
    QVector<Webtoon::UserCut> cuts;
    QVector<Webtoon::UserDiscard> discards;
    QVector<Webtoon::DisabledCut> disabledCuts;
    QVector<Webtoon::UserKeep> keeps;
    QVector<Webtoon::UserUnfold> unfolds;

    bool operator==(const WebtoonPageMarks &other) const
    {
        return cuts == other.cuts && discards == other.discards && disabledCuts == other.disabledCuts &&
                keeps == other.keeps && unfolds == other.unfolds;
    }
    bool operator!=(const WebtoonPageMarks &other) const { return !(*this == other); }
};

void groupWebtoonLayerByPage(const Webtoon::UserMarks &layer, QHash<int, WebtoonPageMarks> *pages)
{
    for (const Webtoon::UserCut &cut : layer.cuts)
        (*pages)[cut.page].cuts.append(cut);
    for (const Webtoon::UserDiscard &discard : layer.discards)
        (*pages)[discard.page].discards.append(discard);
    for (const Webtoon::DisabledCut &disabled : layer.disabledCuts)
        (*pages)[disabled.page].disabledCuts.append(disabled);
    for (const Webtoon::UserKeep &keep : layer.keeps)
        (*pages)[keep.page].keeps.append(keep);
    for (const Webtoon::UserUnfold &unfold : layer.unfolds)
        (*pages)[unfold.page].unfolds.append(unfold);
}

void collectChangedWebtoonLayerPages(const Webtoon::UserMarks &previous, const Webtoon::UserMarks &restored,
                                     QSet<int> *pages)
{
    if (previous == restored) {
        return;
    }
    QHash<int, WebtoonPageMarks> previousPages;
    QHash<int, WebtoonPageMarks> restoredPages;
    groupWebtoonLayerByPage(previous, &previousPages);
    groupWebtoonLayerByPage(restored, &restoredPages);
    for (auto it = restoredPages.constBegin(); it != restoredPages.constEnd(); ++it) {
        const auto before = previousPages.constFind(it.key());
        if (before == previousPages.constEnd() || before.value() != it.value()) {
            pages->insert(it.key());
        }
    }
    for (auto it = previousPages.constBegin(); it != previousPages.constEnd(); ++it) {
        if (!restoredPages.contains(it.key())) {
            pages->insert(it.key());
        }
    }
}

void collectChangedWebtoonJoinPages(const QVector<QPoint> &previous, const QVector<QPoint> &restored,
                                    QSet<int> *pages)
{
    if (previous == restored) {
        return;
    }
    QSet<QPoint> before;
    QSet<QPoint> after;
    for (const QPoint &mark : previous)
        before.insert(mark);
    for (const QPoint &mark : restored)
        after.insert(mark);
    for (const QPoint &mark : std::as_const(before)) {
        if (!after.contains(mark)) {
            pages->insert(mark.x());
        }
    }
    for (const QPoint &mark : std::as_const(after)) {
        if (!before.contains(mark)) {
            pages->insert(mark.x());
        }
    }
}
} // namespace

void Render::restoreWebtoonLayer(const Webtoon::UserMarks &marks, const QVector<QPoint> &joins,
                                 const QVector<qint8> &seams, const QVector<Webtoon::TransformMark> &rotations,
                                 bool dirtyAfterRestore)
{
    if (!isWebtoonActive() || isWebtoonProvisionalView()) {
        return;
    }
    // The reader is looking at one cut of one page: undoing a line must leave
    // them there, not on the first slice of the file page. The row is read
    // before the table is rebuilt; the row itself stays meaningful because the
    // marks name rows, not slice numbers.
    const QVector<Webtoon::Slice> shown = sliceBandsOf(currentIndex, currentSliceIndex);
    const int anchorPage = shown.isEmpty() ? currentIndex : int(shown.first().sourcePage);
    const int anchorRow = shown.isEmpty() ? 0 : int(shown.first().top);

    // What the step changes decides how much is built again, so the old layer is
    // read before it is replaced (W125).
    const Webtoon::UserMarks previousMarks = webtoonUserMarks;
    const QVector<QPoint> previousJoins = webtoonManualJoins;
    const QVector<qint8> previousSeams = webtoonSeamOverrides;

    webtoonUserMarks = Webtoon::normalizeUserMarks(marks);
    webtoonManualJoins = joins;
    webtoonSeamOverrides = seams;
    webtoonRotations = rotations;

    QSet<int> touched;
    collectChangedWebtoonLayerPages(previousMarks, webtoonUserMarks, &touched);
    collectChangedWebtoonJoinPages(previousJoins, webtoonManualJoins, &touched);

    if (previousSeams != seams) {
        // A seam is the run structure itself: this is the same path a hand seam
        // edit takes, and the seam rule decides which runs are cut once more
        // instead of marking the whole book dirty.
        rebuildWebtoonSlices();
        // A layer that changed in the same step is applied to the runs the seam
        // rebuild left settled; one that is already waiting for its cut reads the
        // layer when it runs.
        QSet<int> rebuiltRuns;
        for (const int page : std::as_const(touched)) {
            const int run = webtoonRunStart(page);
            if (run < 0 || webtoonRunFirst.value(run, -1) != run || webtoonRunDirty.value(run, false) ||
                rebuiltRuns.contains(run)) {
                continue;
            }
            rebuiltRuns.insert(run);
            rebuildWebtoonRunFromAutomatic(run);
        }
        rebuildWebtoonNumbering();
    } else if (!touched.isEmpty()) {
        // A line, a range, a kept band or a hand join is a layer over the table
        // the machine already cut: only the runs of the pages whose marks
        // changed are turned into the reader's pages again, once each, and
        // nothing is cut a second time (W125, W131).
        QSet<int> rebuiltRuns;
        for (const int page : std::as_const(touched)) {
            const int run = webtoonRunStart(page);
            if (run < 0 || webtoonRunFirst.value(run, -1) != run || rebuiltRuns.contains(run)) {
                continue;
            }
            rebuiltRuns.insert(run);
            rebuildWebtoonRunFromAutomatic(run);
        }
        if (!rebuiltRuns.isEmpty()) {
            rebuildWebtoonNumbering();
        }
    }
    // A rotation changes no table: the bands are the same rows, and the
    // orientation is applied when the slice is drawn. The anchor and the repaint
    // below are all it needs.
    // Undo and redo leave the layer as a draft; cancelling the manual cut puts
    // the flag back to what it was on entry, so a book that was clean before the
    // session is clean again.
    if (webtoonMarksDirty != dirtyAfterRestore) {
        webtoonMarksDirty = dirtyAfterRestore;
        emit webtoonUserMarksDirtyChanged(dirtyAfterRestore);
    }
    // The branch above already rebuilt what it had to: the runs one by one for
    // a layer-only step, or the whole table for a changed automatic cut. A
    // second `rebuildWebtoonSlices()` here would walk the book again on the UI
    // thread and consume pending dirty runs for nothing (W117, 0062).
    anchorWebtoonToRow(anchorPage, anchorRow);
    invalidate();
    update();
    emit pageChanged(currentIndex);
    emit webtoonSlicingChanged();
}

void Render::applyWebtoonLayerOnly(const Webtoon::UserMarks &marks, bool dirtyAfterRestore)
{
    if (!isWebtoonActive() || isWebtoonProvisionalView()) {
        return;
    }
    const Webtoon::UserMarks previous = webtoonUserMarks;
    webtoonUserMarks = Webtoon::normalizeUserMarks(marks);
    // A marks-only step is cheap, not inert: the run tables are the automatic
    // table with the layer applied, so they have to follow the layer or the next
    // save writes marks the table on screen never showed (W119). Only the runs
    // the two layers touch are rebuilt; the book-wide pass decision 0062 rejected
    // is still avoided.
    if (webtoonUserMarks != previous) {
        QSet<int> pages;
        collectWebtoonLayerPages(previous, &pages);
        collectWebtoonLayerPages(webtoonUserMarks, &pages);
        for (const int page : std::as_const(pages)) {
            const int run = webtoonRunStart(page);
            if (run >= 0 && run < webtoonShapes.size())
                rebuildWebtoonRunFromAutomatic(run);
        }
        rebuildWebtoonNumbering();
        // The step may have removed the slice the reader was on. The frozen
        // canvas keeps showing it (W117), but the next updatePage() must not be
        // handed an index the rebuilt table no longer has.
        const int currentRun = webtoonRunStart(currentIndex);
        if (currentRun >= 0 && currentRun < webtoonRunSlices.size()) {
            const int count = webtoonRunSlices.at(currentRun).size();
            currentSliceIndex = count > 0 ? qBound(0, currentSliceIndex, count - 1) : 0;
        }
    }
    if (webtoonMarksDirty != dirtyAfterRestore) {
        webtoonMarksDirty = dirtyAfterRestore;
        emit webtoonUserMarksDirtyChanged(dirtyAfterRestore);
    }
}

QSize Render::webtoonPageSize(int sourcePage) const
{
    if (sourcePage < 0 || sourcePage >= webtoonSizes.size()) {
        return { };
    }
    return webtoonSizes.at(sourcePage);
}

bool Render::webtoonBandIsBlank(qint32 page, int top, int bottom) const
{
    if (bottom <= top || page < 0 || page >= webtoonGaps.size()) {
        return false;
    }
    // A band the reader asked to keep is theirs, blank or not: bringing a blank
    // back is the point of the mark.
    for (const Webtoon::UserKeep &keep : webtoonUserMarks.keeps) {
        if (keep.page == page && keep.top < bottom && keep.bottom > top) {
            return false;
        }
    }
    // Every row of the band measured as an empty band of the page: there is
    // nothing drawn on it. An unmeasured page has no gaps and answers no.
    int blank = 0;
    for (const Webtoon::Gap &gap : webtoonGaps.at(page)) {
        const int from = qMax(top, gap.top);
        const int to = qMin(bottom, gap.bottom);
        if (to > from) {
            blank += to - from;
        }
    }
    return blank >= bottom - top;
}

QImage Render::webtoonPageImage(int sourcePage)
{
    return decodedSourcePage(sourcePage);
}

QImage Render::webtoonBandImage(int page, int top, int bottom)
{
    if (!isWebtoonActive() || page < 0 || page >= webtoonShapes.size() || bottom <= top) {
        return QImage();
    }
    QImage img = decodedSourcePage(page);
    if (img.isNull()) {
        img.loadFromData(rawDataForPage(page));
    }
    if (img.isNull()) {
        return img;
    }
    const int from = qBound(0, top, img.height() - 1);
    const int to = qBound(from + 1, bottom, img.height());
    img = img.copy(0, from, img.width(), to - from);

    // The orientation of the drawing these rows belong to, then the book's own
    // rotation, as a slice of the same rows is composed. The marks name rows of
    // the drawing, not this hidden band, so the nearest mark on the page is the
    // one that says how the reader turned it.
    quint8 transform = 0;
    int nearest = -1;
    for (const Webtoon::TransformMark &mark : std::as_const(webtoonRotations)) {
        if (mark.page != page) {
            continue;
        }
        const int distance = qAbs(int(mark.row) - from);
        if (nearest < 0 || distance < nearest) {
            nearest = distance;
            transform = mark.transform;
        }
    }
    if (imageRotation > 0 || transform != 0) {
        QTransform pageTransform;
        const int quarter = Webtoon::transformRotation(transform);
        if (quarter != 0) {
            pageTransform.rotate(quarter * 90);
        }
        if (Webtoon::transformMirrored(transform)) {
            QTransform mirror;
            mirror.scale(-1, 1);
            pageTransform = pageTransform * mirror;
        }
        QTransform m;
        if (imageRotation > 0) {
            m.rotate(int(imageRotation));
        }
        m = m * pageTransform;
        img = img.transformed(m, Qt::SmoothTransformation);
    }
    for (int index = 0; index < filters.size(); ++index) {
        img = filters.at(index)->setFilter(img);
    }
    return img;
}

QImage Render::webtoonVirtualPageImage(int virtualPage)
{
    int sourcePage = 0;
    int slice = 0;
    if (!isWebtoonActive() || !viewForVirtualPage(virtualPage, &sourcePage, &slice)) {
        return QImage();
    }

    const QVector<Webtoon::Slice> bands = sliceBandsOf(sourcePage, slice);
    QImage img;
    if (bands.isEmpty()) {
        // A page without a table is a whole file page; the caller only asks for
        // pages of a table that is final.
        img = decodedSourcePage(sourcePage);
        if (img.isNull()) {
            img.loadFromData(rawDataForPage(sourcePage));
        }
    } else if (bands.size() == 1) {
        const Webtoon::Slice &band = bands.first();
        img = decodedSourcePage(band.sourcePage);
        if (img.isNull()) {
            img.loadFromData(rawDataForPage(band.sourcePage));
        }
        if (!img.isNull()) {
            const int top = qBound(0, band.top, img.height() - 1);
            const int bottom = qBound(top + 1, band.bottom, img.height());
            img = img.copy(0, top, img.width(), bottom - top);
        }
    } else {
        int width = 1;
        int height = 0;
        QVector<QImage> parts;
        for (const Webtoon::Slice &band : bands) {
            QImage part = decodedSourcePage(band.sourcePage);
            if (part.isNull()) {
                part.loadFromData(rawDataForPage(band.sourcePage));
            }
            if (part.isNull()) {
                return QImage();
            }
            const int top = qBound(0, band.top, part.height() - 1);
            const int bottom = qBound(top + 1, band.bottom, part.height());
            part = part.copy(0, top, part.width(), bottom - top);
            width = qMax(width, part.width());
            height += part.height();
            parts.append(part);
        }
        img = QImage(width, height, QImage::Format_ARGB32_Premultiplied);
        img.fill(Qt::white);
        QPainter painter(&img);
        int y = 0;
        for (const QImage &part : std::as_const(parts)) {
            painter.drawImage(0, y, part);
            y += part.height();
        }
    }

    if (img.isNull()) {
        return img;
    }

    const quint8 transform = sliceTransform(sourcePage, slice);
    if (transform != 0) {
        QTransform pageTransform;
        const int quarter = Webtoon::transformRotation(transform);
        if (quarter != 0) {
            pageTransform.rotate(quarter * 90);
        }
        if (Webtoon::transformMirrored(transform)) {
            QTransform mirror;
            mirror.scale(-1, 1);
            pageTransform = pageTransform * mirror;
        }
        img = img.transformed(pageTransform, Qt::SmoothTransformation);
    }
    return img;
}

quint8 Render::virtualPageTransform(int virtualPage) const
{
    int sourcePage = 0;
    int slice = 0;
    if (!isWebtoonActive() || !viewForVirtualPage(virtualPage, &sourcePage, &slice)) {
        return Webtoon::kTransformUpright;
    }
    return sliceTransform(sourcePage, slice);
}

bool Render::setWebtoonPeek(int page, int top, int bottom)
{
    clearWebtoonPeek();
    if (!isWebtoonActive() || page < 0 || page >= totalSourcePages() || bottom <= top) {
        return false;
    }
    const QImage image = webtoonBandImage(page, top, bottom);
    if (image.isNull()) {
        return false;
    }
    webtoonPeekSlice = Webtoon::Slice { page, top, bottom };
    webtoonPeekImage = image;
    webtoonPeeking = true;
    return true;
}

void Render::clearWebtoonPeek()
{
    webtoonPeeking = false;
    webtoonPeekSlice = Webtoon::Slice();
    webtoonPeekImage = QImage();
}

QVector<int> Render::webtoonBoundariesForPage(int page) const
{
    QVector<int> rows;
    const int run = webtoonRunStart(page);
    if (run < 0 || run >= webtoonRunSlices.size()) {
        return rows;
    }
    for (const Webtoon::BandedSlice &slice : webtoonRunSlices.at(run)) {
        for (const Webtoon::Slice &band : slice.bands) {
            if (band.sourcePage == page) {
                rows.append(band.top);
                rows.append(band.bottom);
            }
        }
    }
    std::sort(rows.begin(), rows.end());
    rows.erase(std::unique(rows.begin(), rows.end()), rows.end());
    return rows;
}

QVector<int> Render::webtoonAutomaticBoundariesForPage(int page) const
{
    QVector<int> rows;
    const int run = webtoonRunStart(page);
    if (run < 0 || run >= webtoonRunAutomatic.size()) {
        return rows;
    }
    for (const Webtoon::BandedSlice &slice : webtoonRunAutomatic.at(run)) {
        if (slice.bands.isEmpty()) {
            continue;
        }
        const Webtoon::Slice &first = slice.bands.first();
        if (first.sourcePage == page) {
            rows.append(first.top);
        }
        const Webtoon::Slice &last = slice.bands.last();
        if (last.sourcePage == page) {
            rows.append(last.bottom);
        }
    }
    std::sort(rows.begin(), rows.end());
    rows.erase(std::unique(rows.begin(), rows.end()), rows.end());
    return rows;
}

QVector<QPair<int, int>> Render::webtoonCompressedRangesForPage(int page) const
{
    QVector<QPair<int, int>> ranges;
    const int run = webtoonRunStart(page);
    if (run < 0 || run >= webtoonRunAutomatic.size() || page < 0 || page >= webtoonShapes.size()) {
        return ranges;
    }
    const QVector<Webtoon::BandedSlice> &table = webtoonRunAutomatic.at(run);
    if (table.isEmpty() || table.last().bands.isEmpty()) {
        return ranges;
    }
    // The cut stops at the first page it cannot cut yet: a page below the last
    // piece is not hidden, it has not been decided about.
    if (table.last().bands.last().sourcePage < page) {
        return ranges;
    }
    // Every row of the page the automatic table does not show is a row the
    // machine compressed: above its first piece, between two pieces and below
    // its last one. The table itself is not changed.
    return Webtoon::compressedRangesOfPage(table, page, int(webtoonShapes.at(page).height));
}

bool Render::currentPageHidesRows() const
{
    if (!isWebtoonActive()) {
        return false;
    }
    int page = -1;
    int top = 0;
    int bottom = 0;
    int bands = 0;
    Webtoon::CutRule rule;
    if (!currentWebtoonCut(&page, &top, &bottom, &bands, &rule) || page < 0) {
        return false;
    }
    if (!webtoonCompressedRangesForPage(page).isEmpty()) {
        return true;
    }
    for (const Webtoon::UserDiscard &discard : std::as_const(webtoonUserMarks.discards)) {
        if (discard.page == page) {
            return true;
        }
    }
    return false;
}

bool Render::webtoonCutKeyForLine(int page, int row, int *keyPage, int *keyRow) const
{
    const int run = webtoonRunStart(page);
    if (run < 0 || run >= webtoonRunAutomatic.size()) {
        return false;
    }
    const QVector<Webtoon::BandedSlice> &table = webtoonRunAutomatic.at(run);
    int found = Webtoon::kQuietBandRows + 1;
    int nearestPage = -1;
    int nearestRow = -1;
    for (int index = 0; index < table.size(); ++index) {
        const Webtoon::BandedSlice &slice = table.at(index);
        if (slice.bands.isEmpty()) {
            continue;
        }
        // The start of a page below the cut is the key the user layer stores. The
        // row on screen is the edge of a band, and a margin or a dropped range can
        // leave it a few rows away from the row the automatic table was cut at:
        // the nearest boundary within a quiet band is the one the reader grabbed.
        const Webtoon::Slice &first = slice.bands.first();
        if (first.sourcePage == page && index > 0) {
            const int distance = qAbs(int(first.top) - row);
            if (distance <= Webtoon::kQuietBandRows && distance < found) {
                found = distance;
                nearestPage = page;
                nearestRow = first.top;
            }
        }
        const Webtoon::Slice &last = slice.bands.last();
        if (last.sourcePage == page && index + 1 < table.size()) {
            const Webtoon::BandedSlice &next = table.at(index + 1);
            if (!next.bands.isEmpty()) {
                const int distance = qAbs(int(last.bottom) - row);
                if (distance <= Webtoon::kQuietBandRows && distance < found) {
                    found = distance;
                    nearestPage = next.bands.first().sourcePage;
                    nearestRow = next.bands.first().top;
                }
            }
        }
    }
    if (nearestPage < 0) {
        return false;
    }
    if (keyPage != nullptr) {
        *keyPage = nearestPage;
    }
    if (keyRow != nullptr) {
        *keyRow = nearestRow;
    }
    return true;
}

bool Render::webtoonSliceAtRow(int page, int row, Webtoon::BandedSlice *slice) const
{
    const int run = webtoonRunStart(page);
    if (run < 0 || run >= webtoonRunSlices.size()) {
        return false;
    }
    for (const Webtoon::BandedSlice &candidate : webtoonRunSlices.at(run)) {
        for (const Webtoon::Slice &band : candidate.bands) {
            if (band.sourcePage == page && band.top <= row && row < band.bottom) {
                if (slice != nullptr) {
                    *slice = candidate;
                }
                return true;
            }
        }
    }
    return false;
}

bool Render::webtoonWidthsJoinable(int page) const
{
    if (page < 0 || page + 1 >= webtoonSizes.size()) {
        return false;
    }
    const QSize first = webtoonSizes.at(page);
    const QSize next = webtoonSizes.at(page + 1);
    if (!first.isValid() || !next.isValid()) {
        return false;
    }
    const qreal allowed = qBound(0, webtoonWidthTolerance, 10) / 100.0;
    return qAbs(first.width() - next.width()) <= qRound(qMax(first.width(), next.width()) * allowed);
}

bool Render::canJoinCurrentPageWithPrevious() const
{
    if (!isWebtoonActive()) {
        return false;
    }
    const int run = webtoonRunStart(currentIndex);
    if (run < 0 || run >= webtoonRunSlices.size()) {
        return false;
    }
    if (currentSliceIndex > 0) {
        return true;
    }
    return run > 0 && webtoonWidthsJoinable(run - 1);
}

bool Render::canJoinCurrentPageWithNext() const
{
    if (!isWebtoonActive()) {
        return false;
    }
    const int run = webtoonRunStart(currentIndex);
    if (run < 0 || run >= webtoonRunSlices.size()) {
        return false;
    }
    if (currentSliceIndex + 1 < webtoonRunSlices.at(run).size()) {
        return true;
    }
    const int last = webtoonRunLast.value(run, run);
    return last + 1 < webtoonSizes.size() && webtoonWidthsJoinable(last);
}

void Render::applyManualWebtoonEdit(int page, int row)
{
    const int run = webtoonRunStart(page);
    if (run >= 0 && run < webtoonRunDirty.size()) {
        webtoonRunDirty[run] = true;
        webtoonRunWindowRow[run] = qMin(webtoonRunWindowRow.value(run, 0), webtoonRowOfPage(run, page) + row);
    }
    rebuildWebtoonSlices();
    anchorWebtoonToRow(page, row);
    invalidate();
    update();
    saveWebtoonState();
    emit pageChanged(currentIndex);
    emit webtoonSlicingChanged();
}

void Render::dropWebtoonJoinsAcrossShownRows(const Webtoon::UserMarks &previous, const Webtoon::UserMarks &current)
{
    if (webtoonManualJoins.isEmpty() || previous.discards == current.discards) {
        return;
    }

    // Rows that were covered by an old discard and are not covered by a new one.
    QVector<Webtoon::UserDiscard> shown;
    for (const Webtoon::UserDiscard &oldRange : previous.discards) {
        qint32 cursor = oldRange.top;
        for (const Webtoon::UserDiscard &remaining : current.discards) {
            if (remaining.page != oldRange.page) {
                continue;
            }
            if (remaining.bottom <= cursor) {
                continue;
            }
            if (remaining.top >= oldRange.bottom) {
                break;
            }
            if (remaining.top > cursor) {
                shown.append(Webtoon::UserDiscard { oldRange.page, cursor, qMin(oldRange.bottom, remaining.top) });
            }
            cursor = qMax(cursor, remaining.bottom);
            if (cursor >= oldRange.bottom) {
                break;
            }
        }
        if (cursor < oldRange.bottom) {
            shown.append(Webtoon::UserDiscard { oldRange.page, cursor, oldRange.bottom });
        }
    }
    if (shown.isEmpty()) {
        return;
    }

    QVector<QPoint> kept;
    kept.reserve(webtoonManualJoins.size());
    bool dropped = false;
    for (const QPoint &mark : std::as_const(webtoonManualJoins)) {
        const int markPage = mark.x();
        const qint32 markRow = mark.y();
        const int run = webtoonRunStart(markPage);
        bool matched = false;
        bool hasUpper = false;
        Webtoon::Slice lower;
        Webtoon::Slice upper;
        if (run >= 0 && run < webtoonRunSlices.size()) {
            const QVector<Webtoon::BandedSlice> &table = webtoonRunSlices.at(run);
            for (int slice = 0; slice < table.size() && !matched; ++slice) {
                const QVector<Webtoon::Slice> &bands = table.at(slice).bands;
                for (int band = 0; band < bands.size(); ++band) {
                    const Webtoon::Slice &candidate = bands.at(band);
                    if (candidate.sourcePage == markPage &&
                        qAbs(int(candidate.top) - markRow) <= Webtoon::kQuietBandRows) {
                        matched = true;
                        lower = candidate;
                        if (band > 0) {
                            upper = bands.at(band - 1);
                            hasUpper = true;
                        } else if (slice > 0 && !table.at(slice - 1).bands.isEmpty()) {
                            upper = table.at(slice - 1).bands.last();
                            hasUpper = true;
                        }
                        break;
                    }
                }
            }
        }
        bool drop = false;
        if (matched) {
            if (hasUpper) {
                const int upperBottom = webtoonRowOfPage(run, upper.sourcePage) + upper.bottom;
                const int lowerTop = webtoonRowOfPage(run, lower.sourcePage) + lower.top;
                const int runLast = webtoonRunLast.value(run, run);
                for (const Webtoon::UserDiscard &range : std::as_const(shown)) {
                    if (range.page < run || range.page > runLast) {
                        continue;
                    }
                    const int base = webtoonRowOfPage(run, range.page);
                    if (base + range.bottom > upperBottom && base + range.top < lowerTop) {
                        drop = true;
                        break;
                    }
                }
            }
        } else {
            // A join point that is not applied right now must not wake up on
            // the rows this edit makes visible.
            for (const Webtoon::UserDiscard &range : std::as_const(shown)) {
                if (range.page == markPage && markRow >= range.top && markRow <= range.bottom) {
                    drop = true;
                    break;
                }
            }
        }
        if (drop) {
            dropped = true;
        } else {
            kept.append(mark);
        }
    }
    if (dropped) {
        webtoonManualJoins = kept;
    }
}

void Render::applyManualWebtoonJoinEdit(int page, int row)
{
    // A join or an unfold never changes the machine's cut: it is one more page
    // boundary on the table the automatic pass already produced. Cutting the run
    // again from a frozen row inside the page above is what once pulled that
    // page's hidden tail into the joined page.
    const int run = webtoonRunStart(page);
    if (run >= 0 && run < webtoonRunSlices.size()) {
        rebuildWebtoonRunFromAutomatic(run);
        rebuildWebtoonNumbering();
    }
    anchorWebtoonToRow(page, row);
    invalidate();
    update();
    saveWebtoonState();
    emit pageChanged(currentIndex);
    emit webtoonSlicingChanged();
}

void Render::applyManualWebtoonSeamEdit(int page, int row)
{
    // A seam is not one table: the runs themselves change, so the tables are
    // rebuilt from the seams. Which of them is cut again is the seam rule's
    // answer, not this function's -- the run whose seam turned from one known
    // answer into the other is cut once from its first page when
    // `WEBTOON_RECUT_ON_SEAM` is on, and the pages already shown stay as they are
    // when it is off.
    rebuildWebtoonSlices();
    anchorWebtoonToRow(page, row);
    invalidate();
    update();
    saveWebtoonState();
    emit pageChanged(currentIndex);
    emit webtoonSlicingChanged();
}

namespace {

bool webtoonAutomaticSliceHoldsBand(const Webtoon::BandedSlice &automatic, const Webtoon::Slice &band)
{
    for (const Webtoon::Slice &source : automatic.bands) {
        if (source.sourcePage == band.sourcePage && source.top < band.bottom && source.bottom > band.top) {
            return true;
        }
    }
    return false;
}

bool webtoonBandsShareAutomaticSlice(const QVector<Webtoon::BandedSlice> &automatic, const Webtoon::Slice &upper,
                                     const Webtoon::Slice &lower)
{
    for (const Webtoon::BandedSlice &slice : automatic) {
        if (webtoonAutomaticSliceHoldsBand(slice, upper) && webtoonAutomaticSliceHoldsBand(slice, lower)) {
            return true;
        }
    }
    return false;
}

} // namespace

bool Render::joinCurrentPageWithPrevious()
{
    if (!isWebtoonActive() || isWebtoonProvisionalView()) {
        return false;
    }
    const QVector<Webtoon::Slice> bands = sliceBandsOf(currentIndex, currentSliceIndex);
    if (bands.isEmpty()) {
        return false;
    }
    const Webtoon::Slice &top = bands.first();
    if (currentSliceIndex > 0) {
        const int run = webtoonRunStart(currentIndex);
        if (run < 0 || run >= webtoonRunSlices.size() || currentSliceIndex >= webtoonRunSlices.at(run).size()) {
            return false;
        }
        const QVector<Webtoon::BandedSlice> &table = webtoonRunSlices.at(run);
        if (table.at(currentSliceIndex - 1).bands.isEmpty()) {
            return false;
        }
        const Webtoon::Slice &previous = table.at(currentSliceIndex - 1).bands.last();
        const bool sameAutomatic = run < webtoonRunAutomatic.size() &&
                webtoonBandsShareAutomaticSlice(webtoonRunAutomatic.at(run), previous, top);
        return joinWebtoonBoundary(previous, top, sameAutomatic);
    }
    // The page above is the last page of the run before this one: the join
    // crosses a file seam, which merges the two runs.
    const int run = webtoonRunStart(currentIndex);
    if (run <= 0 || !webtoonWidthsJoinable(run - 1) || run - 1 >= webtoonSeamOverrides.size()) {
        return false;
    }
    if (webtoonSeamOverrides.at(run - 1) == 1) {
        return false;
    }
    webtoonSeamOverrides[run - 1] = 1;
    // A seam change rebuilds the runs themselves, not one table.
    applyManualWebtoonSeamEdit(top.sourcePage, top.top);
    return true;
}

bool Render::joinCurrentPageWithNext()
{
    if (!isWebtoonActive() || isWebtoonProvisionalView()) {
        return false;
    }
    const int run = webtoonRunStart(currentIndex);
    if (run < 0 || run >= webtoonRunSlices.size()) {
        return false;
    }
    const QVector<Webtoon::BandedSlice> &table = webtoonRunSlices.at(run);
    if (currentSliceIndex + 1 < table.size()) {
        const QVector<Webtoon::Slice> bands = sliceBandsOf(currentIndex, currentSliceIndex);
        if (bands.isEmpty() || table.at(currentSliceIndex + 1).bands.isEmpty()) {
            return false;
        }
        const Webtoon::Slice &lower = table.at(currentSliceIndex + 1).bands.first();
        const bool sameAutomatic = run < webtoonRunAutomatic.size() &&
                webtoonBandsShareAutomaticSlice(webtoonRunAutomatic.at(run), bands.last(), lower);
        return joinWebtoonBoundary(bands.last(), lower, sameAutomatic);
    }
    const QVector<Webtoon::Slice> bands = sliceBandsOf(currentIndex, currentSliceIndex);
    if (bands.isEmpty()) {
        return false;
    }
    const int last = webtoonRunLast.value(run, run);
    if (last + 1 >= webtoonSizes.size() || !webtoonWidthsJoinable(last) || last >= webtoonSeamOverrides.size()) {
        return false;
    }
    if (webtoonSeamOverrides.at(last) == 1) {
        return false;
    }
    webtoonSeamOverrides[last] = 1;
    applyManualWebtoonSeamEdit(bands.first().sourcePage, bands.first().top);
    return true;
}

bool Render::joinWebtoonBoundary(const Webtoon::Slice &upper, const Webtoon::Slice &lower, bool sameAutomaticSlice)
{
    // The boundary is the row the page above ends at and the one below starts
    // at. A line at that row makes them equal; a fold left a blank between them.
    // Rows are counted from each band's own file page, so bands of two pages
    // cannot overlap: only the bands of one page are compared. A joined page
    // that spans a file seam is not refused for the height of the page above.
    if (lower.sourcePage < 0 || lower.top < 0 || upper.sourcePage < 0 || upper.bottom < 0) {
        return false;
    }
    if (upper.sourcePage == lower.sourcePage && upper.bottom > lower.top) {
        return false;
    }
    const int page = lower.sourcePage;
    const int row = lower.top;
    // The reader's latest answer wins on this boundary: a line they drew or the
    // unfold left by taking a fold apart goes away. The machine's slice then
    // joins the two pieces on its own. Only marks inside one automatic slice can
    // hold its boundary apart; across two automatic slices a mark in the gap
    // belongs to the lower piece and is not this boundary's answer.
    bool cleared = false;
    if (sameAutomaticSlice) {
        if (upper.sourcePage == lower.sourcePage) {
            cleared = Webtoon::clearBoundaryMarks(&webtoonUserMarks, page, upper.bottom, row);
        } else {
            cleared = Webtoon::clearBoundaryMarks(&webtoonUserMarks, page, row, row);
        }
    }
    QVector<QPoint> kept;
    kept.reserve(webtoonManualJoins.size());
    bool hadJoin = false;
    for (const QPoint &mark : std::as_const(webtoonManualJoins)) {
        if (mark.x() == page && qAbs(mark.y() - row) <= Webtoon::kQuietBandRows) {
            if (!cleared) {
                hadJoin = true;
            }
        } else {
            kept.append(mark);
        }
    }
    if (cleared) {
        // A mark that split this boundary and a join mark cannot both stay.
        webtoonManualJoins = kept;
        applyManualWebtoonJoinEdit(page, row);
        return true;
    }
    if (hadJoin) {
        return false;
    }
    webtoonManualJoins = kept;
    webtoonManualJoins.append(QPoint(page, row));
    applyManualWebtoonJoinEdit(page, row);
    return true;
}

bool Render::currentPageHasManualJoin() const
{
    if (!isWebtoonActive()) {
        return false;
    }
    const QVector<Webtoon::Slice> bands = sliceBandsOf(currentIndex, currentSliceIndex);
    if (bands.isEmpty()) {
        return false;
    }
    const Webtoon::Slice &top = bands.first();
    for (const QPoint &mark : std::as_const(webtoonManualJoins)) {
        if (mark.x() == top.sourcePage && qAbs(mark.y() - top.top) <= Webtoon::kQuietBandRows) {
            return true;
        }
        // A join inside the page: the mark sits at the top of a band that
        // continues the one before it.
        for (int band = 1; band < bands.size(); ++band) {
            const Webtoon::Slice &lower = bands.at(band);
            if (mark.x() == lower.sourcePage && qAbs(mark.y() - lower.top) <= Webtoon::kQuietBandRows) {
                return true;
            }
        }
    }
    const int run = webtoonRunStart(currentIndex);
    if (run < 0 || run >= webtoonRunSlices.size()) {
        return false;
    }
    const QVector<Webtoon::BandedSlice> &table = webtoonRunSlices.at(run);
    if (currentSliceIndex + 1 < table.size()) {
        const Webtoon::Slice &band = table.at(currentSliceIndex + 1).bands.first();
        for (const QPoint &mark : std::as_const(webtoonManualJoins)) {
            if (mark.x() == band.sourcePage && qAbs(mark.y() - band.top) <= Webtoon::kQuietBandRows) {
                return true;
            }
        }
    }
    // A hand-made seam on either side of the page: the one above it when the page
    // opens a file, and the one that runs through it when its bands come from
    // either side of a file boundary.
    const int firstPage = bands.first().sourcePage;
    if (bands.first().top <= 0 && firstPage > 0 && firstPage - 1 < webtoonSeamOverrides.size() &&
        webtoonSeamOverrides.at(firstPage - 1) == 1) {
        return true;
    }
    for (int band = 1; band < bands.size(); ++band) {
        const int upper = bands.at(band - 1).sourcePage;
        if (bands.at(band).sourcePage == upper) {
            continue;
        }
        if (upper < webtoonSeamOverrides.size() && webtoonSeamOverrides.at(upper) == 1) {
            return true;
        }
    }
    return false;
}

Render::WebtoonUnjoinAction Render::currentWebtoonUnjoinAction() const
{
    WebtoonUnjoinAction action;
    if (!isWebtoonActive()) {
        return action;
    }
    const QVector<Webtoon::Slice> bands = sliceBandsOf(currentIndex, currentSliceIndex);
    if (bands.isEmpty()) {
        return action;
    }
    // The reader's own join comes first: it is the mark the click is about.
    if (currentPageHasManualJoin()) {
        action.kind = WebtoonUnjoinAction::Kind::Manual;
        return action;
    }
    // Only a seam inside the page merged two file pages into one page. A page
    // that merely starts at row 0 of a file page sits below a seam; it is not
    // merged with the page above it, and there is nothing to take apart.
    for (int band = 1; band < bands.size(); ++band) {
        const int upper = bands.at(band - 1).sourcePage;
        if (bands.at(band).sourcePage == upper) {
            continue;
        }
        // `-1` means the automatic answer made this join. A manual or forced
        // join (`1`) belongs to the reader, and `currentPageHasManualJoin`
        // already answered for it.
        if (webtoonSeamOverrides.value(upper, -1) == -1) {
            action.kind = WebtoonUnjoinAction::Kind::Automatic;
            action.pair = upper;
        }
        return action;
    }
    // A page rule may have folded two drawings of one file page together. The
    // blank between them is the machine's own boundary: the reader can take the
    // fold apart without drawing anything. A page whose gap is already unfolded
    // has one drawing per page and is offered the answer back below.
    for (int band = 1; band < bands.size(); ++band) {
        const Webtoon::Slice &above = bands.at(band - 1);
        const Webtoon::Slice &below = bands.at(band);
        if (above.sourcePage != below.sourcePage || above.bottom >= below.top) {
            continue;
        }
        bool unfolded = false;
        for (const Webtoon::UserUnfold &unfold : std::as_const(webtoonUserMarks.unfolds)) {
            if (unfold.page == above.sourcePage && unfold.row >= above.bottom && unfold.row < below.top) {
                unfolded = true;
                break;
            }
        }
        if (!unfolded) {
            action.kind = WebtoonUnjoinAction::Kind::Fold;
            return action;
        }
    }
    // A seam or a fold the reader took apart is not a join any more: the same
    // `Join above` / `Join below` buttons put it back, so there is no restore
    // state here (0053). The machine's own answer is still in its table.
    return action;
}
bool Render::unjoinCurrentPage()
{
    if (!isWebtoonActive() || isWebtoonProvisionalView()) {
        return false;
    }
    const WebtoonUnjoinAction action = currentWebtoonUnjoinAction();
    if (action.kind == WebtoonUnjoinAction::Kind::None) {
        return false;
    }
    const QVector<Webtoon::Slice> bands = sliceBandsOf(currentIndex, currentSliceIndex);
    if (bands.isEmpty()) {
        return false;
    }
    if (action.kind == WebtoonUnjoinAction::Kind::Fold) {
        // One click takes every fold of this page apart: each gap between two
        // drawings of the same file page becomes a page boundary. The marks name
        // the machine's own blank, so the automatic slice is not changed and the
        // restore can put the fold back.
        bool added = false;
        for (int band = 1; band < bands.size(); ++band) {
            const Webtoon::Slice &above = bands.at(band - 1);
            const Webtoon::Slice &below = bands.at(band);
            if (above.sourcePage != below.sourcePage || above.bottom >= below.top) {
                continue;
            }
            bool unfolded = false;
            for (const Webtoon::UserUnfold &unfold : std::as_const(webtoonUserMarks.unfolds)) {
                if (unfold.page == above.sourcePage && unfold.row >= above.bottom && unfold.row < below.top) {
                    unfolded = true;
                    break;
                }
            }
            if (!unfolded) {
                webtoonUserMarks.unfolds.append(Webtoon::UserUnfold { above.sourcePage, above.bottom });
                added = true;
            }
        }
        if (!added) {
            return false;
        }
        applyManualWebtoonJoinEdit(bands.first().sourcePage, bands.first().top);
        return true;
    }
    if (action.kind == WebtoonUnjoinAction::Kind::Automatic) {
        // The reader's mark only: the machine's join and the measurement keep
        // their rows, so the ordinary join button can put the answer back.
        if (action.pair < 0 || action.pair >= webtoonSeamOverrides.size() ||
            webtoonSeamOverrides.at(action.pair) != -1) {
            return false;
        }
        webtoonSeamOverrides[action.pair] = 0;
        applyManualWebtoonSeamEdit(bands.first().sourcePage, bands.first().top);
        return true;
    }
    const int run = webtoonRunStart(currentIndex);
    if (run < 0 || run >= webtoonRunSlices.size()) {
        return false;
    }
    const QVector<Webtoon::BandedSlice> &table = webtoonRunSlices.at(run);

    // The marks that hold this page to the one above, to the one below, and to the
    // bands it already carries (a join the reader made earlier).
    QVector<Webtoon::Slice> boundaries;
    boundaries.append(bands.first());
    for (int band = 1; band < bands.size(); ++band) {
        boundaries.append(bands.at(band));
    }
    if (currentSliceIndex + 1 < table.size()) {
        boundaries.append(table.at(currentSliceIndex + 1).bands.first());
    }
    const int firstPage = bands.first().sourcePage;
    const bool seamAbove = bands.first().top <= 0 && firstPage > 0 &&
            firstPage - 1 < webtoonSeamOverrides.size() && webtoonSeamOverrides.at(firstPage - 1) == 1;
    // A seam join inside the page: two of its bands come from either side of a
    // file boundary, and the override on that boundary is what holds them.
    int seamInside = -1;
    for (int band = 1; band < bands.size(); ++band) {
        const int upper = bands.at(band - 1).sourcePage;
        if (bands.at(band).sourcePage == upper) {
            continue;
        }
        if (upper < webtoonSeamOverrides.size() && webtoonSeamOverrides.at(upper) == 1) {
            seamInside = upper;
            break;
        }
    }

    QVector<QPoint> kept;
    bool removed = false;
    for (const QPoint &mark : std::as_const(webtoonManualJoins)) {
        bool belongs = false;
        for (const Webtoon::Slice &band : std::as_const(boundaries)) {
            if (mark.x() == band.sourcePage && qAbs(mark.y() - band.top) <= Webtoon::kQuietBandRows) {
                belongs = true;
                break;
            }
        }
        if (belongs) {
            removed = true;
        } else {
            kept.append(mark);
        }
    }
    if (seamInside >= 0) {
        // The reader says "apart" now. Writing `-1` would let the machine's
        // answer come back and could leave the two pages joined after the click
        // (0053): one entry has to take every join apart.
        webtoonSeamOverrides[seamInside] = 0;
        removed = true;
    }
    if (seamAbove) {
        webtoonSeamOverrides[firstPage - 1] = 0;
        removed = true;
    }
    if (!removed) {
        return false;
    }
    webtoonManualJoins = kept;
    if (seamAbove || seamInside >= 0) {
        // A seam change rebuilds the runs themselves, not one table; it also
        // covers any mark that went with it, because the table is cut again.
        applyManualWebtoonSeamEdit(bands.first().sourcePage, bands.first().top);
    } else {
        // A join inside a run is undone on the table the machine already cut:
        // cutting the run again would move the pages the reader already saw.
        applyManualWebtoonJoinEdit(bands.first().sourcePage, bands.first().top);
    }
    return true;
}

void Render::setStoredWebtoonState(const Webtoon::State &state)
{
    pendingWebtoonState = state;
    hasPendingWebtoonState = state.decided && !state.sizes.isEmpty();
}

void Render::setStoredWebtoonPosition(const Webtoon::ReadingPosition &position)
{
    pendingWebtoonPosition = position;
    hasPendingWebtoonPosition = position.isValid();
}

bool Render::applyPendingWebtoonPosition()
{
    if (!hasPendingWebtoonPosition || !webtoonPositionReady || !webtoonPositionRestorable) {
        return false;
    }
    const Webtoon::ReadingPosition saved = pendingWebtoonPosition;
    if (!saved.isValid()) {
        clearPendingWebtoonPosition();
        return false;
    }
    if (!isWebtoonActive()) {
        // Slicing is off or the original pages are up: leave the restore
        // pending in case the mode opens the sliced pages on the next turn. A
        // user navigation or the next open clears it.
        return false;
    }
    if (saved.sourcePage < 0 || saved.sourcePage >= totalSourcePages()) {
        clearPendingWebtoonPosition();
        return false;
    }
    const QVector<Webtoon::Slice> bands = sliceBandsOf(saved.sourcePage, saved.sliceIndex);
    if (bands.isEmpty() || bands.first().sourcePage != saved.sourcePage) {
        if (!isWebtoonCutTableFinal()) {
            // The run that holds the slice is still waiting for its table; keep
            // the restore pending and ask for that run first.
            focusWebtoonPage(saved.sourcePage);
            return false;
        }
        clearPendingWebtoonPosition();
        return false;
    }
    const int actualVirtual = virtualPageOf(saved.sourcePage, saved.sliceIndex);
    if (!Webtoon::readingPositionFits(saved, Webtoon::kAnalysisVersion, Webtoon::kSlicingVersion, actualVirtual,
                                      isWebtoonCutTableFinal())) {
        clearPendingWebtoonPosition();
        return false;
    }
    const bool changed = currentIndex != saved.sourcePage || currentSliceIndex != saved.sliceIndex;
    if (currentIndex != saved.sourcePage && comic != nullptr) {
        comic->setIndex(saved.sourcePage);
    }
    previousIndex = saved.sourcePage;
    currentIndex = saved.sourcePage;
    currentSliceIndex = saved.sliceIndex;
    clearPendingWebtoonPosition();
    return changed;
}

void Render::startWebtoonAnalysis()
{
    if (!hasLoadedComic()) {
        return;
    }

    const int pageCount = totalSourcePages();
    resetWebtoonData();
    webtoonPositionRestorable = false;
    // A book this session cuts is new data; an adopted one is not (see the stored
    // state branch below).
    webtoonCutDataFresh = false;
    webtoonShapes = QVector<Webtoon::PageShape>(pageCount);
    webtoonSeams = QVector<int>(qMax(0, pageCount - 1), -1);
    webtoonSeamOverrides = QVector<qint8>(qMax(0, pageCount - 1), -1);
    webtoonSeamRequested = QVector<bool>(qMax(0, pageCount - 1), false);
    webtoonSeamForeground = QVector<bool>(qMax(0, pageCount - 1), false);
    webtoonSeamPrescan = QVector<bool>(qMax(0, pageCount - 1), false);
    webtoonScanPage = -1;
    webtoonContentCursor = 0;
    webtoonSweepPages.clear();
    if (webtoonSlicingEnabled) {
        prepareWebtoonSlicingTables();
    }

    // A stored state saves the measurement: the database first, then the per
    // user cache. Both are checked against the page count, because a file that
    // changed must not be read with the old table.
    Webtoon::State stored;
    if (hasPendingWebtoonState && pendingWebtoonState.isValidFor(pageCount)) {
        stored = pendingWebtoonState;
    } else if (Webtoon::Cache::load(comicPath, &stored) && !stored.isValidFor(pageCount)) {
        stored = Webtoon::State();
    }
    hasPendingWebtoonState = false;

    // The log outlives the cache's book limit, so it is what makes a session's
    // pages come back when the cache has already evicted the book (I26).
    openWebtoonMeasurementLog(comicPath, pageCount);

    if (stored.isValidFor(pageCount) && stored.decided) {
        // A library database written before the seams or the content measurement
        // were stored has the sizes but not those tables; the per-user cache may
        // already know them, and reading them again would make the reader walk
        // the whole book.
        //
        // A seam sampled by an older rule is dropped first: the cache may already
        // hold the answer of the current rule, and the sweep must fill in the rest.
        if (stored.analysisVersion != Webtoon::kAnalysisVersion) {
            stored.joins.clear();
            // The band rule changed what a gap is; the bands measured by the
            // older rule are not reused.
            stored.bands.clear();
            stored.quiet.clear();
            stored.ink.clear();
            stored.inkBins.clear();
            stored.frameInk.clear();
            stored.borderRows.clear();
            stored.inkScale.clear();
            stored.dominant.clear();
            stored.dominantPair.clear();
            stored.neutral.clear();
            stored.balloons.clear();
            stored.textLines.clear();
            stored.structure.clear();
            stored.contentMeasured.clear();
        }
        if (stored.joins.isEmpty() || stored.contentMeasured.isEmpty() || stored.rotations.isEmpty()) {
            Webtoon::State cached;
            if (Webtoon::Cache::load(comicPath, &cached) && cached.isValidFor(pageCount) && cached.decided) {
                if (stored.joins.isEmpty() && cached.analysisVersion == Webtoon::kAnalysisVersion) {
                    stored.joins = cached.joins;
                }
                if (stored.contentMeasured.isEmpty() && cached.analysisVersion == Webtoon::kAnalysisVersion) {
                    stored.bands = cached.bands;
                    stored.quiet = cached.quiet;
                    stored.ink = cached.ink;
                    stored.inkBins = cached.inkBins;
                    stored.frameInk = cached.frameInk;
                    stored.borderRows = cached.borderRows;
                    stored.inkScale = cached.inkScale;
                    stored.dominant = cached.dominant;
                    stored.dominantPair = cached.dominantPair;
                    stored.neutral = cached.neutral;
                    stored.balloons = cached.balloons;
                    stored.textLines = cached.textLines;
                    stored.structure = cached.structure;
                    stored.tone = cached.tone;
                    stored.toneShare = cached.toneShare;
                    stored.contentMeasured = cached.contentMeasured;
                    if (stored.background.isEmpty()) {
                        stored.background = cached.background;
                    }
                    if (stored.backgroundCandidates.isEmpty()) {
                        stored.backgroundCandidates = cached.backgroundCandidates;
                    }
                }
                if (stored.rotations.isEmpty()) {
                    stored.rotations = cached.rotations;
                }
                if (stored.forcedSplits.isEmpty()) {
                    stored.forcedSplits = cached.forcedSplits;
                }
                if (stored.userMarks.isEmpty()) {
                    stored.userMarks = cached.userMarks;
                }
                if (stored.manualJoins.isEmpty()) {
                    stored.manualJoins = cached.manualJoins;
                }
                if (stored.seamOverrides.isEmpty()) {
                    stored.seamOverrides = cached.seamOverrides;
                }
            }
        }
        // The log is the newest part of the measurement: a page appended while
        // the sweep ran is here even when the cache was evicted before this open,
        // and the state it completes may come from a file written by another
        // build. What the log has is at the current versions by construction.
        if (webtoonMeasureLog != nullptr && webtoonMeasureLog->load(&stored) > 0) {
            stored.analysisVersion = Webtoon::kAnalysisVersion;
        }
        // The table this book comes with is the one its storage holds: adopting it
        // is not a change, so it is not written back. A state that still has pages
        // to measure clears this again below, because the sweep will cut them.
        webtoonCutDataFresh = true;
        webtoonPositionRestorable = true;
        if (hasPendingWebtoonPosition && pendingWebtoonPosition.isValid() &&
            pendingWebtoonPosition.analysisVersion == Webtoon::kAnalysisVersion &&
            pendingWebtoonPosition.slicingVersion == Webtoon::kSlicingVersion &&
            pendingWebtoonPosition.sourcePage >= 0 && pendingWebtoonPosition.sourcePage < pageCount) {
            // Cut the run that holds the saved slice first (H35): the restore
            // lands on its table as soon as the initial open arrives.
            currentIndex = pendingWebtoonPosition.sourcePage;
        }
        adoptWebtoonState(stored);
        if (webtoonDetected) {
            // A stored book may predate the background rule: the candidates come
            // from the stored page colours, and an automatic choice is adopted
            // without measuring anything again.
            evaluateWebtoonBackground();
        }
        if (webtoonSlicingEnabled) {
            // A table adopted from the file already answers what the sweep would
            // measure, so the sweep does not start (I27). Measuring this comic
            // again is still a menu item, and it drops the table first.
            if (!webtoonTableAdopted) {
                sampleWebtoonJoins();
                sampleWebtoonContent();
            }
        }
        // A stored book that was only half measured is being swept now; the file
        // next to it is written when the table is complete. An adopted table is
        // complete without the measurement, so it counts here too (I27).
        webtoonCutDataFresh = isWebtoonCutTableFinal();
        // What storage holds, adopted: an open does not rewrite it (I22).
        webtoonStateFromStorage = true;
        webtoonMeasurementOriginValue = Webtoon::MeasurementOrigin::Resumed;
        // A folder comic emits openAt before numPages, so the initial open may
        // already have run before the stored table was adopted. Apply here too;
        // an archive that opens the other way applies in renderAt instead.
        if (webtoonPositionReady) {
            const bool restored = applyPendingWebtoonPosition();
            if (restored) {
                invalidate();
                update();
                sampleWebtoonJoins();
                sampleWebtoonContent();
                emit pageChanged(currentIndex);
            }
        }
        return;
    }

    // Without a stored measurement the cut table is this session's own: a
    // saved slice from another table cannot name a page of it.
    clearPendingWebtoonPosition();

    // Measure what is already loaded. The rest is measured as the comic
    // produces it, in pageRawDataReady().
    // Without a stored state the log may still hold the measurement: the cache
    // dropped the book, but its pages were appended beside it (I26).
    webtoonMeasurementOriginValue = applyWebtoonMeasurementLog() ? Webtoon::MeasurementOrigin::Resumed
                                                                 : Webtoon::MeasurementOrigin::Fresh;
    for (int page = 0; page < pageCount; ++page) {
        if (pageIsReady(page)) {
            measureWebtoonPage(page);
        }
    }
    sampleWebtoonSeams();
    if (webtoonSlicingEnabled) {
        sampleWebtoonContent();
    }
    emit webtoonSlicingChanged();
}

void Render::adoptWebtoonState(const Webtoon::State &state)
{
    const int pageCount = totalSourcePages();
    webtoonShapes = QVector<Webtoon::PageShape>(pageCount);
    webtoonShapesMeasured = 0;
    for (int page = 0; page < pageCount && page < state.sizes.size(); ++page) {
        const QSize size = state.sizes.at(page);
        if (size.isValid() && !size.isEmpty()) {
            webtoonShapes[page].width = size.width();
            webtoonShapes[page].height = size.height();
            ++webtoonShapesMeasured;
        }
    }
    webtoonDetectionDone = true;
    webtoonDetected = state.webtoon;
    // `complete` is about the page shapes: every size is known, whatever the
    // content sweep still has to read. A state written by a rescan has every
    // size and no content, and it must not keep the shape scan waiting for a
    // measurement it will never make (the page is not requested again).
    webtoonComplete = webtoonShapesMeasured >= pageCount;
    // The seams the reader sampled before are restored with the shapes: they are
    // what makes a run of joined pages.
    webtoonSeams = QVector<int>(qMax(0, pageCount - 1), -1);
    webtoonSeamRequested = QVector<bool>(qMax(0, pageCount - 1), false);
    webtoonSeamForeground = QVector<bool>(qMax(0, pageCount - 1), false);
    webtoonScanPage = -1;
    // A seam sampled by an older rule is not trusted: the rule decides which
    // drawings join, and a stale answer would keep the wrong pages apart. The
    // sweep measures those pairs again, in the background.
    if (state.analysisVersion == Webtoon::kAnalysisVersion) {
        for (int pair = 0; pair < webtoonSeams.size() && pair < state.joins.size(); ++pair) {
            webtoonSeams[pair] = qBound(-1, int(state.joins.at(pair)), 2);
        }
    }

    // The content measurement and the pages the reader turned sideways came
    // with it. A database or cache written before they existed simply has none;
    // the background sweep fills them in. A measurement made by an older rule is
    // discarded: the background rule changed what a gap is, and a stale band
    // would keep the wrong rows on the page.
    const bool contentCurrent = state.analysisVersion == Webtoon::kAnalysisVersion;
    webtoonBands = contentCurrent ? state.bands : QVector<QVector<Webtoon::EmptyBand>>();
    webtoonQuiet = contentCurrent ? state.quiet : QVector<QVector<quint8>>();
    webtoonInk = contentCurrent ? state.ink : QVector<QVector<quint8>>();
    webtoonInkBins = contentCurrent ? state.inkBins : QVector<QVector<quint16>>();
    webtoonFrameInk = contentCurrent ? state.frameInk : QVector<QVector<quint8>>();
    webtoonBorderRows = contentCurrent ? state.borderRows : QVector<QVector<int>>();
    webtoonInkScale = contentCurrent ? state.inkScale : QVector<qreal>();
    webtoonDominant = contentCurrent ? state.dominant : QVector<QVector<quint8>>();
    webtoonDominantPair = contentCurrent ? state.dominantPair : QVector<QVector<quint8>>();
    webtoonNeutral = contentCurrent ? state.neutral : QVector<QVector<quint8>>();
    webtoonBalloons = contentCurrent ? state.balloons : QVector<QVector<Webtoon::TextRegion>>();
    webtoonTextLines = contentCurrent ? state.textLines : QVector<QVector<Webtoon::TextRegion>>();
    webtoonStructure = contentCurrent ? state.structure : QVector<QVector<quint8>>();
    webtoonPaper = contentCurrent ? state.paper : QVector<QVector<quint8>>();
    webtoonFill = contentCurrent ? state.fill : QVector<QVector<quint8>>();
    webtoonTone = contentCurrent ? state.tone : QVector<quint32>();
    webtoonToneShare = contentCurrent ? state.toneShare : QVector<QVector<quint8>>();
    webtoonContentMeasured = contentCurrent ? state.contentMeasured : QVector<bool>();
    webtoonBackground = state.background;
    webtoonBackgroundCandidates = state.backgroundCandidates;
    webtoonBackgroundAsked = state.backgroundAsked;
    webtoonRotations = state.rotations;
    webtoonUserMarks = Webtoon::normalizeUserMarks(state.userMarks);
    if (webtoonUserMarks.cuts.isEmpty() && !state.forcedSplits.isEmpty()) {
        // A build before the user layer stored the lines as forced splits. The
        // rows name the same drawing, so they move into the layer once.
        for (const QPoint &mark : state.forcedSplits) {
            Webtoon::UserCut cut;
            cut.page = mark.x();
            cut.row = mark.y();
            webtoonUserMarks.cuts.append(cut);
        }
        webtoonUserMarks = Webtoon::normalizeUserMarks(webtoonUserMarks);
    }
    webtoonManualJoins = state.manualJoins;
    // The adopted layer is what was stored: nothing is pending after an open.
    webtoonMarksDirty = false;
    webtoonSeamOverrides = QVector<qint8>(qMax(0, pageCount - 1), -1);
    for (int pair = 0; pair < webtoonSeamOverrides.size() && pair < state.seamOverrides.size(); ++pair) {
        const qint8 value = state.seamOverrides.at(pair);
        webtoonSeamOverrides[pair] = (value == 0 || value == 1) ? value : -1;
    }
    // A measurement of an older build also carries the pages the reader once
    // jumped to, each of which started a run of its own. Those anchors are not
    // adopted: the cut they made was a decision taken before the seam of the
    // place was known, and keeping it would keep cutting a drawing at the file
    // boundary. The runs are built from the seams alone.
    webtoonBands.resize(pageCount);
    webtoonGaps.resize(pageCount);
    webtoonAuditGaps.resize(pageCount);
    webtoonQuiet.resize(pageCount);
    webtoonInk.resize(pageCount);
    webtoonInkBins.resize(pageCount);
    webtoonFrameInk.resize(pageCount);
    webtoonBorderRows.resize(pageCount);
    webtoonInkScale.resize(pageCount);
    webtoonDominant.resize(pageCount);
    webtoonDominantPair.resize(pageCount);
    webtoonNeutral.resize(pageCount);
    webtoonBalloons.resize(pageCount);
    webtoonTextLines.resize(pageCount);
    webtoonStructure.resize(pageCount);
    webtoonPaper.resize(pageCount);
    webtoonFill.resize(pageCount);
    webtoonTone.resize(pageCount);
    webtoonToneShare.resize(pageCount);
    webtoonContentMeasured.resize(pageCount);
    webtoonContentRequested = QVector<bool>(pageCount, false);
    webtoonContentForeground = QVector<bool>(pageCount, false);
    webtoonContentPrescan = QVector<bool>(pageCount, false);
    webtoonContentCursor = 0;
    webtoonSweepPages.clear();
    recomputeAllWebtoonGaps();
    // The state on screen is the one storage holds; nothing to rewrite until a
    // measurement or an edit changes it (I22).
    webtoonStateFromStorage = true;

    // Only a sliced webtoon needs the slice table; a page manga, or a webtoon
    // whose slicing switch is off, only needs the classification.
    if (webtoonSlicingEnabled) {
        // A table the book came with is installed instead of cut (I27): a book
        // copied to another machine opens on the pages it was written with, and
        // the sweep does not start at all. A book whose measurement is *also*
        // stored cuts from the measurement instead: the measurement can answer an
        // edit, and a table cannot.
        if (state.hasTable() && !state.contentComplete() && adoptWebtoonCutTable(state)) {
            webtoonCutPending = false;
        } else {
            // The table of the run on screen first, on this turn: the first paint
            // cannot show a cut page without it. The rest of the book is cut after
            // it, a time slice at a time, so the loader keeps the thread and the
            // page never waits for the whole table (H35).
            webtoonCutPending = true;
            if (cutPendingWebtoonRuns(kWebtoonCutSliceMs)) {
                scheduleWebtoonRebuild();
            }
        }
    }
    // A page manga only adopts its classification: the buffer holds the same
    // whole pages before and after, so it is kept. A sliced webtoon changes the
    // shape of the page and decodes its bands again.
    if (isWebtoonActive()) {
        invalidate();
    }
    update();
    emit webtoonSlicingChanged();
}

void Render::measureWebtoonPage(int sourcePage)
{
    if (sourcePage < 0 || sourcePage >= webtoonShapes.size() || comic == nullptr) {
        return;
    }
    // 0 means "not measured yet"; -1 is a page that could not be read.
    if (webtoonShapes.at(sourcePage).width != 0) {
        return;
    }

    const QSize size = Webtoon::pageSizeOf(rawDataForPage(sourcePage));
    if (!size.isValid() || size.isEmpty()) {
        webtoonShapes[sourcePage].width = -1;
    } else {
        webtoonShapes[sourcePage].width = size.width();
        webtoonShapes[sourcePage].height = size.height();
    }
    ++webtoonShapesMeasured;
    // A page whose measurement came from the log was stored before its shape was
    // known: the gaps between its drawings need the page height, so they are
    // computed now that it is here (I26).
    if (webtoonContentMeasured.value(sourcePage, false)) {
        recomputeWebtoonGaps(sourcePage);
    }

    if (webtoonDetected && webtoonSlicingEnabled) {
        // The page is part of a run now: the slices span the seams, so the table
        // has to be rebuilt instead of counted page by page. The rebuild waits
        // for the end of the turn and takes a time slice of the book: a burst of
        // measured pages is one rebuild, and the loader keeps the thread.
        const int run = webtoonRunStart(sourcePage);
        if (run >= 0 && run < webtoonRunDirty.size()) {
            webtoonRunDirty[run] = true;
        }
        webtoonCutPending = true;
        scheduleWebtoonRebuild();
    }
    noteWebtoonStateChanged();

    if (!webtoonDetectionDone) {
        sampleWebtoonSeams();
    }
    updateWebtoonCompletion();
    emit webtoonProgressChanged();
}

void Render::sampleWebtoonSeams()
{
    if (webtoonDetectionDone) {
        return;
    }
    const int pageCount = webtoonShapes.size();
    if (pageCount < 2) {
        decideWebtoon();
        return;
    }

    // A dozen pages are enough to see what the book is made of. Asking for a
    // fixed prefix is what keeps the first slices from waiting for the whole
    // file to be read.
    const int minimum = qMin(24, pageCount);
    if (webtoonShapesMeasured < minimum) {
        return;
    }

    const Webtoon::Detection aspectOnly = Webtoon::detect(webtoonShapes);
    const bool enoughForShort = webtoonShapesMeasured >= kMinPagesForShortDecision;
    if (aspectOnly.tallFraction >= 0.6 || clearlyAStrip(webtoonShapes) ||
        (enoughForShort && aspectOnly.shortFraction >= 0.6)) {
        // The shape of the pages decides on its own; decoding pairs is wasted.
        decideWebtoon();
        return;
    }

    if (webtoonPairsPending > 0) {
        return;
    }

    if (webtoonShapesMeasured >= pageCount) {
        // The book is over and its shapes are ambiguous; the seams have to break
        // the tie, and if they cannot, the safe answer stands.
        decideWebtoon();
        return;
    }

    if (webtoonSeamsAsked > 0) {
        // The sample was taken once. An answer it could not confirm is
        // "unknown", not a reason to ask the same pairs again: the complete book
        // decides (see `decideWebtoon`).
        return;
    }

    // The pages are between the two thresholds. A few consecutive pairs of the
    // measured pages decide most of these books.
    QVector<int> pairsToMeasure;
    for (int pair = 0; pair + 1 < pageCount && pairsToMeasure.size() < 4; ++pair) {
        if (webtoonShapes.at(pair).isValid() && webtoonShapes.at(pair + 1).isValid() &&
            rawDataForPage(pair).size() > 0 && rawDataForPage(pair + 1).size() > 0) {
            pairsToMeasure.append(pair);
        }
    }
    if (pairsToMeasure.isEmpty()) {
        decideWebtoon();
        return;
    }
    webtoonSeamsAsked = pairsToMeasure.size();
    webtoonPairsPending = pairsToMeasure.size();
    for (int pair : std::as_const(pairsToMeasure)) {
        webtoonScanner->enqueuePair(pair, rawDataForPage(pair), rawDataForPage(pair + 1));
    }
}

void Render::sampleWebtoonJoins()
{
    if (!webtoonDetected || !webtoonSlicingEnabled || webtoonSeams.isEmpty()) {
        return;
    }
    if (webtoonTableAdopted && !webtoonTableMeasurementAsked) {
        return;
    }
    updateWebtoonScanPosition();

    const int pageCount = webtoonShapes.size();
    // P0: the seam above and the seam below the page on screen. They are what its
    // cut needs: the run starts where the seam above it breaks and ends where the
    // seam below it breaks.
    for (const int pair : { currentIndex - 1, currentIndex }) {
        requestWebtoonSeam(pair, Webtoon::ScanPriority::Foreground);
    }

    // P1: the seams ahead of the reader, so the page it is about to turn to is cut
    // with both of its neighbours known. The window moves with the reader; see
    // `updateWebtoonScanPosition`.
    const int ahead = qMin(pageCount - 2, currentIndex + kWebtoonLookaheadPages - 1);
    for (int pair = currentIndex + 1; pair <= ahead; ++pair) {
        requestWebtoonSeam(pair, Webtoon::ScanPriority::Prescan);
    }

    // P1b: the seams above the reader, so a backward turn finds the page above
    // cut with its own neighbours instead of waiting for the sweep (H17). The
    // seam below the page on screen is foreground, so this starts two pages up.
    const int behind = qMax(0, currentIndex - kWebtoonLookaheadPages);
    for (int pair = currentIndex - 2; pair >= behind; --pair) {
        requestWebtoonSeam(pair, Webtoon::ScanPriority::Prescan);
    }

    // P2: the rest of the book, one pair at a time. The virtual page numbers are
    // only exact once every seam is known, and this is what fills them in while
    // the reader reads. A jump does not interrupt it: the sweep keeps its cursor.
    //
    // It runs on the pages the loader has already delivered, even while the rest
    // of the book is still being read: a pair is only asked for when both of its
    // pages are here, and the sweep tier runs at the lowest priority with one pair
    // in flight, so the loader keeps the cores. Waiting for `imagesLoaded` made a
    // slow read look like a stuck sweep (H38).
    if (isWebtoonSweepPaused() || isWebtoonSweepHeld()) {
        return;
    }
    const int pairCount = pageCount - 1;
    bool gaveUp = false;
    if (!webtoonJoinsComplete() && webtoonSweepPair < 0 && pairCount > 0) {
        for (int step = 0; step < pairCount; ++step) {
            const int pair = (webtoonSweepCursor + step) % pairCount;
            if (!isWebtoonSeamSampleable(pair)) {
                // A page whose shape never arrived cannot be sampled by any retry
                // once the loader is done and every shape has been measured: one
                // unreadable page must not keep the whole book open (H36).
                const bool shapesSettled = webtoonSourceLoadingFinished && webtoonComplete;
                const bool pageMissing = shapesSettled &&
                        (!webtoonShapes.value(pair).isValid() || !webtoonShapes.value(pair + 1).isValid());
                if (pageMissing && !webtoonSeamGivenUp.contains(pair)) {
                    webtoonSeamGivenUp.insert(pair);
                    gaveUp = true;
                }
                continue;
            }
            const QByteArray firstData = rawDataForPage(pair);
            const QByteArray nextData = rawDataForPage(pair + 1);
            if (firstData.isEmpty() || nextData.isEmpty()) {
                // The loader is done and the bytes are still not here: nothing
                // this sweep can do will produce them. Settle the pair so the
                // book can complete, and let a page that arrives later put it
                // back into the sweep.
                if (webtoonSourceLoadingFinished && !webtoonSeamGivenUp.contains(pair)) {
                    webtoonSeamGivenUp.insert(pair);
                    gaveUp = true;
                }
                continue;
            }
            webtoonSeamRequested[pair] = true;
            webtoonSweepPair = pair;
            webtoonSweepCursor = (pair + 1) % pairCount;
            webtoonScanner->enqueuePair(pair, firstData, nextData, Webtoon::ScanPriority::Sweep);
            break;
        }
    }
    if (gaveUp) {
        // The completeness changed without an answer: the table and the file have
        // to be built again the way a measured seam builds them.
        scheduleWebtoonRebuild();
        emit webtoonProgressChanged();
    }
}

void Render::requestWebtoonSeam(int pair, Webtoon::ScanPriority priority)
{
    if (pair < 0 || pair >= webtoonSeams.size() || webtoonSeams.at(pair) != -1) {
        return;
    }
    if (!webtoonShapes.value(pair).isValid() || !webtoonShapes.value(pair + 1).isValid()) {
        return;
    }
    // Both pages have to be readable; only a jump asks for them on their own.
    // The sweep and the pre-scan only use pages the sequential loader has already
    // delivered: a second read of a solid archive decompresses every page before
    // this one, and asking for the pages ahead while the loader is already reading
    // the book is what made a long book open slowly.
    const QByteArray firstData = rawDataForPage(pair);
    const QByteArray nextData = rawDataForPage(pair + 1);
    if (firstData.isEmpty() || nextData.isEmpty()) {
        if (priority == Webtoon::ScanPriority::Foreground) {
            requestWebtoonPageBytes(pair);
            requestWebtoonPageBytes(pair + 1);
        }
        return;
    }
    // Three workers: the page on screen, the pre-scan ahead of the reader, and the
    // sweep over the rest of the book. A request from a higher tier queues the
    // pair again there, so the page on screen never waits behind the sweep; the
    // lower-tier copy is dropped by its generation check if it has not started.
    const bool foreground = priority == Webtoon::ScanPriority::Foreground;
    const bool prescan = priority == Webtoon::ScanPriority::Prescan;
    if (foreground) {
        if (webtoonSeamForeground.value(pair, false)) {
            return;
        }
        webtoonSeamForeground[pair] = true;
    } else if (prescan) {
        if (webtoonSeamPrescan.value(pair, false) || webtoonSeamForeground.value(pair, false)) {
            return;
        }
        webtoonSeamPrescan[pair] = true;
    } else if (webtoonSeamRequested.value(pair, false)) {
        return;
    }
    webtoonSeamRequested[pair] = true;
    if (webtoonScanner == nullptr) {
        return;
    }
    webtoonScanner->enqueuePair(pair, firstData, nextData, priority);
}

void Render::updateWebtoonScanPosition()
{
    if (webtoonScanPage == currentIndex) {
        return;
    }
    webtoonScanPage = currentIndex;
    resetWebtoonPrescan();
    if (webtoonDetected && webtoonSlicingEnabled) {
        scheduleWebtoonRebuild();
    }
}

void Render::resetWebtoonPrescan()
{
    if (webtoonScanner != nullptr) {
        // Only the pre-scan worker: the page on screen is a foreground job and the
        // sweep has its own worker and keeps its cursor.
        webtoonScanner->invalidate(Webtoon::ScanPriority::Prescan);
    }
    // The jobs of that worker are gone, so the flags that say their pages were
    // asked for have to go with them. A measured page keeps its measurement, a
    // foreground job keeps its flag, and the page the sweep has in flight keeps
    // its own: those workers were not invalidated.
    for (int page = 0; page < webtoonContentRequested.size(); ++page) {
        if (webtoonSweepPages.contains(page)) {
            continue;
        }
        if (!webtoonContentForeground.value(page, false) && !webtoonContentMeasured.value(page, false)) {
            webtoonContentRequested[page] = false;
            if (page < webtoonContentPrescan.size()) {
                webtoonContentPrescan[page] = false;
            }
        }
    }
    for (int pair = 0; pair < webtoonSeamRequested.size(); ++pair) {
        if (pair == webtoonSweepPair) {
            continue;
        }
        if (!webtoonSeamForeground.value(pair, false) && webtoonSeams.value(pair, -1) < 0) {
            webtoonSeamRequested[pair] = false;
            if (pair < webtoonSeamPrescan.size()) {
                webtoonSeamPrescan[pair] = false;
            }
        }
    }
}

bool Render::isWebtoonSeamSampleable(int pair) const
{
    if (pair < 0 || pair >= webtoonSeams.size()) {
        return false;
    }
    if (webtoonSeams.at(pair) != -1 || webtoonSeamRequested.value(pair, false)) {
        return false;
    }
    return webtoonShapes.value(pair).isValid() && webtoonShapes.value(pair + 1).isValid();
}

bool Render::webtoonJoinsComplete() const
{
    if (webtoonShapes.size() <= 1) {
        return true;
    }
    if (webtoonSeams.size() < webtoonShapes.size() - 1) {
        return false;
    }
    for (int pair = 0; pair < webtoonSeams.size(); ++pair) {
        // A pair whose pages the loader never produced is settled without an
        // answer: asking again cannot bring the page, and one bad page must not
        // keep the whole table off the disk (H36).
        if (webtoonSeams.at(pair) < 0 && !webtoonSeamGivenUp.contains(pair)) {
            return false;
        }
    }
    return true;
}

void Render::onWebtoonJoinMeasured(int pair, int seam)
{
    if (pair < 0 || pair >= webtoonSeams.size()) {
        return;
    }
    // The answer of the sweep, not of the pages around the reader: only it moves
    // the sweep's own clock and rate (H36).
    const bool sweepJob = pair == webtoonSweepPair;
    if (sweepJob) {
        webtoonSweepPair = -1;
        noteWebtoonSweepAnswer(&webtoonSeamSweepProgressAt);
    }
    // A foreground answer clears the pair's stall count too: it is measured, so
    // the tries the sweep spent on it are history.
    webtoonSeamStalls.remove(pair);
    webtoonSeamRequested[pair] = false;
    if (pair < webtoonSeamForeground.size()) {
        webtoonSeamForeground[pair] = false;
    }
    if (pair < webtoonSeamPrescan.size()) {
        webtoonSeamPrescan[pair] = false;
    }

    seam = qBound(-1, seam, 2);
    if (webtoonSeams.at(pair) == seam || !webtoonDetected) {
        sampleWebtoonJoins();
        emit webtoonProgressChanged();
        return;
    }
    webtoonSeams[pair] = seam;
    webtoonUnloggedSeams.insert(pair);
    noteWebtoonStateChanged();

    // The seam decides whether the two pages are one strip, so the runs of both
    // pages have to be built again. Only those two are cut again, and the rebuild
    // waits for the end of the event loop turn.
    for (const int page : { pair, pair + 1 }) {
        const int run = webtoonRunStart(page);
        if (run >= 0 && run < webtoonRunDirty.size()) {
            webtoonRunDirty[run] = true;
        }
    }
    scheduleWebtoonRebuild();

    if (webtoonJoinsComplete()) {
        // Every seam is known: this is the state worth storing.
        saveWebtoonState();
    }
    sampleWebtoonJoins();
    emit webtoonProgressChanged();
}

void Render::requestWebtoonContent(int page, Webtoon::ScanPriority priority)
{
    if (page < 0 || page >= webtoonContentMeasured.size() || page >= webtoonContentRequested.size()) {
        return;
    }
    if (webtoonContentMeasured.at(page)) {
        return;
    }
    // The page has to be readable before it can be measured. Only a jump reads a
    // page on its own: the pre-scan and the sweep wait for the sequential loader
    // that is already reading the book. Asking for the pages ahead here opens a
    // second archive per page and, on a solid one, decompresses every page before
    // the wanted one again, while the loader is doing the same work.
    const QByteArray data = rawDataForPage(page);
    if (data.isEmpty()) {
        if (priority == Webtoon::ScanPriority::Foreground) {
            requestWebtoonPageBytes(page);
        }
        return;
    }
    // Same three tiers as the seams; see `requestWebtoonSeam`.
    const bool foreground = priority == Webtoon::ScanPriority::Foreground;
    const bool prescan = priority == Webtoon::ScanPriority::Prescan;
    if (foreground) {
        if (webtoonContentForeground.value(page, false)) {
            return;
        }
        webtoonContentForeground[page] = true;
    } else if (prescan) {
        if (webtoonContentPrescan.value(page, false) || webtoonContentForeground.value(page, false)) {
            return;
        }
        webtoonContentPrescan[page] = true;
    } else if (webtoonContentRequested.value(page, false)) {
        return;
    }
    webtoonContentRequested[page] = true;
    if (webtoonScanner == nullptr) {
        return;
    }
    webtoonScanner->enqueuePage(page, data, priority);
}

void Render::onWebtoonPageMeasured(int page, const Webtoon::PageMeasurement &measurement)
{
    if (page < 0 || page >= webtoonContentMeasured.size()) {
        return;
    }
    // Same split as the seams: the sweep's pages move the sweep's clock, the
    // pages around the reader do not (H36).
    const bool sweepJob = webtoonSweepPages.contains(page);
    if (sweepJob) {
        noteWebtoonSweepAnswer(&webtoonContentSweepProgressAt);
    }
    // Whether this page is the one that completes the measurement: it has to be
    // asked before the flag is set, otherwise the final state is never stored.
    const bool wasComplete = webtoonContentComplete();
    webtoonSweepPages.remove(page);
    if (page < webtoonContentRequested.size()) {
        webtoonContentRequested[page] = false;
    }
    if (page < webtoonContentForeground.size()) {
        webtoonContentForeground[page] = false;
    }
    if (page < webtoonContentPrescan.size()) {
        webtoonContentPrescan[page] = false;
    }
    // A page that could not be decoded is still marked measured: retrying it
    // forever would keep the sweep on one page and the numbering inexact.
    webtoonContentMeasured[page] = true;
    // The log keeps the page even when the cache is evicted before the session
    // ends; a page that could not be decoded is worth a record too, because
    // "measured, no content" is an answer.
    webtoonUnloggedPages.insert(page);
    noteWebtoonStateChanged();
    if (measurement.isMeasured()) {
        webtoonBands[page] = measurement.bands;
        webtoonQuiet[page] = measurement.quiet;
        webtoonInk[page] = measurement.ink;
        webtoonInkBins[page] = measurement.inkBins;
        webtoonFrameInk[page] = measurement.frameInk;
        webtoonBorderRows[page] = measurement.borderRows;
        webtoonInkScale[page] = measurement.inkScale;
        webtoonDominant[page] = measurement.dominant;
        webtoonDominantPair[page] = measurement.dominantPair;
        webtoonNeutral[page] = measurement.neutral;
        webtoonBalloons[page] = measurement.balloons;
        webtoonTextLines[page] = measurement.textLines;
        webtoonStructure[page] = measurement.structure;
        webtoonPaper[page] = measurement.paper;
        webtoonFill[page] = measurement.fill;
        webtoonTone[page] = measurement.tone;
        webtoonToneShare[page] = measurement.toneShare;
        recomputeWebtoonGaps(page);
    }

    // Only the run of this page has to be cut again, and only from the row where
    // its table stopped. The rebuild is left to the end of the event loop turn:
    // a burst of measured pages then costs one rebuild, not one each.
    //
    // A sweep page far from the reader changes the numbering, not the page on
    // screen: cutting the whole measured tail again for each of them is the
    // quadratic part of opening a long book, so it waits. The pages the cut of
    // the reader's window needs are the ones within the lookahead, and a jump
    // asks for its own page at foreground priority. When the sweep ends, every
    // run is cut once with the complete measurement.
    const bool nearReader = qAbs(page - currentIndex) <= 2 * kWebtoonLookaheadPages;
    // A page far from the reader can still be the one the sequential cut of a
    // run is waiting for: the run's table stops at its first unmeasured page,
    // which for a reader deep in a long run is hundreds of pages above. Its
    // measurement has to retry that run, or the table waits for the end of the
    // whole sweep while the page on screen stays whole.
    bool unblocksRun = false;
    if (webtoonDetected) {
        const int run = webtoonRunStart(page);
        if (run >= 0 && run < webtoonRunSlices.size()) {
            const int frontier = webtoonRunCutFrontier(run);
            const int runLast = webtoonRunLast.value(run, run);
            unblocksRun = frontier >= 0 && (page == frontier || (page == frontier + 1 && frontier < runLast));
        }
    }
    if (webtoonDetected && (nearReader || unblocksRun)) {
        const int run = webtoonRunStart(page);
        if (run >= 0 && run < webtoonRunDirty.size()) {
            webtoonRunDirty[run] = true;
        }
        scheduleWebtoonRebuild();
    }

    const bool nowComplete = webtoonContentComplete();
    if (nowComplete && !wasComplete) {
        // The measurement is complete, but the pages already published stay as
        // they are: finishing the book only fills in the pages below the frozen
        // row, which the rebuild scheduled above does. A reader who has already
        // turned past a page must not see it change when the sweep ends, and the
        // state is worth storing now that every page is measured.
        //
        // The sweep pages far from the reader were measured without a rebuild
        // (see above), so the numbering is one pass behind: cut every run once
        // with the complete measurement, a time slice at a time, since the page
        // on screen already has its table. Only the runs are marked: a table is
        // replaced when its new cut is ready, so a run the loop has not reached
        // yet is still the table the reader was shown (H40).
        markWebtoonRunsDirty(false);
        webtoonCutPending = true;
        scheduleWebtoonRebuild();
        saveWebtoonState();
        emit webtoonSlicingChanged();
    }

    evaluateWebtoonBackground();
    sampleWebtoonContent();
    emit webtoonProgressChanged();
}

void Render::sampleWebtoonContent()
{
    if (!webtoonDetected || !webtoonSlicingEnabled || webtoonContentMeasured.size() != webtoonShapes.size()) {
        return;
    }
    if (webtoonTableAdopted && !webtoonTableMeasurementAsked) {
        return;
    }
    updateWebtoonScanPosition();

    const int pageCount = webtoonShapes.size();
    // P0: the page on screen and its two neighbours. One page either side is what
    // its cut needs: the seam above may join it to the page above, the one below
    // may join it to the page below, and both have to be measured for either to
    // happen.
    for (int page = qMax(0, currentIndex - 1); page <= qMin(pageCount - 1, currentIndex + 1); ++page) {
        requestWebtoonContent(page, Webtoon::ScanPriority::Foreground);
    }

    // P1: the pages ahead of the reader, a window that moves with it. They are
    // measured with the reader free to turn to them, not because the book is
    // being measured; a jump rebuilds the window (see
    // `updateWebtoonScanPosition`) instead of queueing another one behind it. This
    // is the pre-scan worker: a jump throws it away without touching the page on
    // screen or the sweep.
    for (int page = currentIndex + 1; page <= qMin(pageCount - 1, currentIndex + kWebtoonLookaheadPages);
         ++page) {
        requestWebtoonContent(page, Webtoon::ScanPriority::Prescan);
    }

    // P1b: the same window above the reader. A backward turn would otherwise
    // wait for the sweep to reach those pages (H17); the page on screen and its
    // two neighbours stay foreground, so the prescan never queues a copy of
    // them.
    const int behind = qMax(0, currentIndex - kWebtoonLookaheadPages);
    for (int page = currentIndex - 2; page >= behind; --page) {
        requestWebtoonContent(page, Webtoon::ScanPriority::Prescan);
    }

    // P2: the rest of the book, one page at a time. The virtual page numbers are
    // only exact once every page has been measured, and this is what fills them in
    // while the reader reads. A jump does not interrupt it: the sweep keeps its
    // cursor, and only the page it had in flight is measured again.
    //
    // It runs on the pages the loader has already delivered: one page in flight
    // while the file is still being read, a few once it is done. The sweep tier is
    // the lowest-priority one, and the loader never waits behind a burst of
    // decodes it did not ask for. Waiting for `imagesLoaded` made a slow read look
    // like a stuck sweep (H38).
    if (isWebtoonSweepPaused() || isWebtoonSweepHeld()) {
        return;
    }
    const int jobs = webtoonSourceLoadingFinished ? kWebtoonSweepJobs : 1;
    if (webtoonContentComplete() || webtoonSweepPages.size() >= jobs || webtoonScanner == nullptr) {
        return;
    }
    // A few pages in flight, not one: the sweep is the whole book and its pages
    // are independent. The cursor walks every page in turn, so the sweep still
    // covers the book exactly once.
    int examined = 0;
    while (!webtoonContentComplete() && webtoonSweepPages.size() < jobs && examined < pageCount) {
        const int page = webtoonContentCursor;
        webtoonContentCursor = (webtoonContentCursor + 1) % pageCount;
        ++examined;
        if (webtoonContentMeasured.value(page, false)) {
            continue;
        }
        // Another tier already asked for this page; its answer is the measurement.
        if (webtoonContentRequested.value(page, false)) {
            continue;
        }
        if (rawDataForPage(page).isEmpty()) {
            // The loader is done and this page has no bytes: no measurement can
            // arrive for it. It is settled as measured-but-empty, the same as a
            // page whose image cannot be decoded, so one unreadable page does not
            // keep the whole book open (H36). The settle is deferred: its handler
            // calls this function again, and a book with several unreadable pages
            // must not recurse once per page.
            if (webtoonSourceLoadingFinished) {
                QTimer::singleShot(0, this, [this, page] {
                    if (!webtoonContentMeasured.value(page, false)) {
                        webtoonContentSweepProgressAt = QDateTime::currentMSecsSinceEpoch();
                        onWebtoonPageMeasured(page, Webtoon::PageMeasurement());
                    }
                });
            }
            continue;
        }
        webtoonSweepPages.insert(page);
        requestWebtoonContent(page, Webtoon::ScanPriority::Sweep);
    }
}

void Render::decideWebtoon()
{
    if (webtoonDetectionDone || webtoonShapes.isEmpty() || webtoonShapesMeasured == 0) {
        return;
    }

    const Webtoon::Detection detection = Webtoon::detect(webtoonShapes, webtoonSeams, webtoonSeamsAsked);
    const bool enoughForShort = webtoonShapesMeasured >= kMinPagesForShortDecision;
    const bool veryTall = clearlyAStrip(webtoonShapes);
    const bool conclusive = detection.tallFraction >= 0.6 || veryTall ||
            (enoughForShort && detection.shortFraction >= 0.6);
    // A seam decides only from the sample it asked for, and only when every
    // sampled pair answered. A pair whose pages could not be read is `Unknown`;
    // two continuous pairs beside it are not a full sample, so the book stays
    // "unknown" until it is complete (H20).
    const bool seamSaysWebtoon = detection.seamSampleConfirmed() && detection.measuredPairs >= 2 &&
            detection.seamContinuity >= 0.6;
    const bool complete = webtoonShapesMeasured >= webtoonShapes.size();

    if (!conclusive && !seamSaysWebtoon && !complete) {
        // Still ambiguous: wait for more pages instead of guessing on a prefix.
        return;
    }

    webtoonDetectionDone = true;
    // A page that is clearly a strip wins over a couple of short pages: the
    // detector itself gives shortFraction priority, which a title page can tilt.
    webtoonDetected = veryTall || detection.webtoon;
    webtoonPairsPending = 0;
    if (webtoonScanner != nullptr) {
        webtoonScanner->reset();
    }
    // A job dropped by the reset would otherwise keep the sweep waiting forever.
    webtoonSweepPair = -1;
    webtoonSweepPages.clear();
    webtoonSeamRequested.fill(false);
    webtoonSeamForeground.fill(false);
    webtoonSeamPrescan.fill(false);
    webtoonContentRequested.fill(false);
    webtoonContentForeground.fill(false);
    webtoonContentPrescan.fill(false);
    webtoonScanPage = -1;

    updateWebtoonCompletion();
    if (webtoonSlicingEnabled) {
        rebuildWebtoonSlices();
    }
    // The pages already decoded for the buffer were decoded as whole pages; a
    // band of them has to be decoded again. A page manga (or a webtoon whose
    // slicing is off) keeps the buffer: the classification did not change how
    // the page is drawn, and dropping it would discard the prefetched next page
    // just when the reader turns to it.
    if (isWebtoonActive()) {
        invalidate();
    }
    update();
    saveWebtoonState();
    emit webtoonSlicingChanged();

    if (!webtoonDetected) {
        // The page grouping was held back while the comic could be a webtoon.
        startSpreadAnalysis();
    } else if (webtoonSlicingEnabled) {
        // The page on screen may be the middle of a run: the seams around it
        // decide how it is cut.
        sampleWebtoonJoins();
        sampleWebtoonContent();
        evaluateWebtoonBackground();
    }
    emit webtoonProgressChanged();
}

Webtoon::SliceSettings Render::webtoonSliceSettings() const
{
    Webtoon::SliceSettings settings;
    settings.minPanelAspect = webtoonMinPanelAspect;
    settings.widthTolerance = qBound(0, webtoonWidthTolerance, 10) / 100.0;
    settings.gapMode = webtoonGapMode;
    settings.gapMarginMode = webtoonGapMarginMode;
    settings.gapMarginPixels = webtoonGapMarginPixels;
    settings.gapMarginPercent = webtoonGapMarginPercent;
    settings.maxPageAspect = webtoonPageAspect;
    settings.dialogueOvershoot = Webtoon::SliceSettings().dialogueOvershoot;
    return settings;
}

void Render::buildWebtoonRuns()
{
    const int pageCount = webtoonShapes.size();
    QVector<int> firstOf(pageCount, -1);
    QVector<int> lastOf(pageCount, -1);

    QVector<QSize> &sizes = webtoonSizes;
    sizes.clear();
    sizes.reserve(pageCount);
    for (const Webtoon::PageShape &shape : std::as_const(webtoonShapes)) {
        sizes.append(shape.size());
    }

    // The tallest page of the file: the page limit and the yellow mark of a
    // joined page are both relative to it.
    webtoonMaxSourceHeightValue = 0;
    for (const Webtoon::PageShape &shape : std::as_const(webtoonShapes)) {
        if (shape.isValid()) {
            webtoonMaxSourceHeightValue = qMax(webtoonMaxSourceHeightValue, shape.height);
        }
    }

    Webtoon::SliceSettings settings = webtoonSliceSettings();

    // Two pages only read as one strip when the bottom of the first continues
    // into the top of the next one and both are cut at the same width. A blank
    // side does not join: the drawing that ends before it is finished, and the
    // next file starts a new one, so the padding is where the page boundary goes.
    webtoonEffectiveSeams = webtoonSeams;
    for (int pair = 0; pair < webtoonEffectiveSeams.size() && pair < webtoonSeamOverrides.size(); ++pair) {
        if (webtoonSeamOverrides.at(pair) >= 0) {
            webtoonEffectiveSeams[pair] = webtoonSeamOverrides.at(pair);
        }
    }
    // A file boundary that cut a line of letters in two is not a page boundary,
    // whatever the edge measurement says: it saw two drawings meet, and breaking
    // there shaves the line (the page above cannot keep any more of it, the file
    // ends). Joining the two files lets the blank above the line end the page
    // instead. A break the reader made by hand is left alone.
    for (int pair = 0; pair + 1 < sizes.size() && pair < webtoonEffectiveSeams.size(); ++pair) {
        if (webtoonSeamOverrides.value(pair, -1) == 0 || webtoonEffectiveSeams.at(pair) == 1) {
            continue;
        }
        if (Webtoon::textStraddlesSeam(webtoonBalloons.value(pair), sizes.at(pair).height(),
                                       webtoonBalloons.value(pair + 1), sizes.at(pair + 1).height(),
                                       Webtoon::kSeamTextRows)) {
            webtoonEffectiveSeams[pair] = 1;
        }
    }
    // The reader's join is a page boundary on the table, not a new measurement:
    // the slicer keeps cutting the file page above the seam exactly as the
    // machine cut it, and the two pages on screen are joined afterwards. A
    // reader's break is a real cut and stays in the seams the slicer reads.
    webtoonCutSeams = webtoonEffectiveSeams;
    for (int pair = 0; pair < webtoonCutSeams.size() && pair < webtoonSeamOverrides.size(); ++pair) {
        if (webtoonSeamOverrides.at(pair) == 1) {
            const int raw = webtoonSeams.value(pair, -1);
            webtoonCutSeams[pair] = raw < 0 ? 0 : raw;
        }
    }
    // A seam that turns from one known answer into another after pages were
    // published is a structural change: the page above it either ends where the
    // drawing continues, or was joined into a page that the file boundary ends.
    // A seam that was merely not measured yet is not one: nothing above it has
    // been published, because a page waits for the seam of its window. A seam the
    // reader set is not the measurement changing: its page join is applied to the
    // tables below (`readerSeamJoin`), and the run is not cut again. Only a seam
    // the measurement itself moved re-cuts.
    const QVector<int> seamChanges = Webtoon::changedSeams(webtoonPublishedSeams, webtoonEffectiveSeams);
    QVector<int> changedPairs;
    for (const int pair : seamChanges) {
        if (webtoonSeamOverrides.value(pair, -1) != 1) {
            changedPairs.append(pair);
        }
    }
    const auto joined = [this, &sizes, &settings](int page) {
        if (page < 0 || page + 1 >= sizes.size()) {
            return false;
        }
        // A hand-made answer wins over the sampled seam: the reader may know that
        // two files continue each other even when the sampled edge disagrees.
        if (webtoonEffectiveSeams.value(page, -1) != 1) {
            return false;
        }
        const QSize first = sizes.at(page);
        const QSize next = sizes.at(page + 1);
        if (!first.isValid() || !next.isValid()) {
            return false;
        }
        // A run has one width; a mismatch would show as a step at the seam.
        const qreal allowed = qMax(0.0, settings.widthTolerance);
        return qAbs(first.width() - next.width()) <= qRound(qMax(first.width(), next.width()) * allowed);
    };

    for (int page = 0; page < pageCount;) {
        int last = page;
        if (sizes.at(page).isValid()) {
            while (joined(last)) {
                ++last;
            }
        }
        for (int member = page; member <= last; ++member) {
            firstOf[member] = page;
            lastOf[member] = last;
        }
        page = last + 1;
    }

    if (webtoonRunSlices.size() != pageCount) {
        webtoonRunSlices.resize(pageCount);
    }
    if (webtoonRunAutomatic.size() != pageCount) {
        webtoonRunAutomatic.resize(pageCount);
    }
    if (webtoonRunAutomaticOrigins.size() != pageCount) {
        webtoonRunAutomaticOrigins.resize(pageCount);
    }
    if (webtoonRunOrigins.size() != pageCount) {
        webtoonRunOrigins.resize(pageCount);
    }
    if (webtoonRunRejections.size() != pageCount) {
        webtoonRunRejections.resize(pageCount);
    }
    if (webtoonRunTableLast.size() != pageCount || webtoonRunWindowRow.size() != pageCount ||
        webtoonRunDirty.size() != pageCount) {
        webtoonRunTableLast = QVector<int>(pageCount, -1);
        webtoonRunWindowRow = QVector<int>(pageCount, 0);
        webtoonRunDirty = QVector<bool>(pageCount, false);
    }
    if (webtoonSliceCounts.size() != pageCount) {
        webtoonSliceCounts = QVector<int>(pageCount, 1);
    }

    // The tables follow the runs. A page that is no longer the first page of a
    // run loses its table, and a run that changed loses the part of its table
    // that no longer applies: its pages are cut again rather than shown with a
    // boundary that a seam has since removed.
    for (int page = 0; page < pageCount; ++page) {
        const bool isRunStart = firstOf.at(page) == page;
        const bool wasRunStart = webtoonRunFirst.value(page, -1) == page;
        if (wasRunStart && !isRunStart) {
            // The run that opened here was taken over by the run above it: the two
            // are one strip now. Its pages were cut and shown as a run of their
            // own, so they move onto the run that took it over, whole -- the table,
            // the frozen row, the rejected cuts -- instead of being cut again from
            // the seam. A shown page is final; a seam the reader joined becomes one
            // page on the table just below, and only a seam the measurement moved
            // is cut again (`changedPairs` below).
            //
            // They move only when the run above has nothing left to cut before
            // them: its table reached its own last file page. A run that stopped
            // earlier still has a hole between its table and this one, and lifting
            // its frozen row over that hole would drop the pages in it.
            const int newStart = firstOf.value(page, -1);
            // A seam the reader joined is a page boundary, not a new measurement:
            // the two pages on screen become one, and nothing is cut again. The
            // machine answer's re-cut stays in `changedPairs` below; this mark is
            // applied to the tables the reader is looking at.
            const bool readerSeamJoin = webtoonSeamOverrides.value(page - 1, -1) >= 0 &&
                    webtoonEffectiveSeams.value(page - 1, -1) == 1;
            bool mergedReaderJoin = false;
            if (newStart >= 0 && newStart < page && webtoonRunTableLast.value(newStart, -1) >= page - 1) {
                const int offset = webtoonRowOfPage(newStart, page);
                webtoonRunSlices[newStart] += webtoonRunSlices.at(page);
                webtoonRunAutomatic[newStart] += webtoonRunAutomatic.at(page);
                for (Webtoon::SliceOrigin origin : std::as_const(webtoonRunAutomaticOrigins[page])) {
                    origin.top += offset;
                    origin.bottom += offset;
                    webtoonRunAutomaticOrigins[newStart].append(origin);
                }
                for (Webtoon::SliceOrigin origin : std::as_const(webtoonRunOrigins[page])) {
                    origin.top += offset;
                    origin.bottom += offset;
                    webtoonRunOrigins[newStart].append(origin);
                }
                for (Webtoon::RejectedCut rejection : std::as_const(webtoonRunRejections[page])) {
                    rejection.row += offset;
                    rejection.wanted += offset;
                    webtoonRunRejections[newStart].append(rejection);
                }
                webtoonRunWindowRow[newStart] = qMax(webtoonRunWindowRow.value(newStart, 0), offset + webtoonRunWindowRow.value(page, 0));
                webtoonRunTableLast[newStart] = qMax(webtoonRunTableLast.value(newStart, -1), webtoonRunTableLast.value(page, -1));

                // The last page the upper table shows and the first one of the
                // lower table are the two pages on screen: the reader's join makes
                // them one page with their own bands. The seam page keeps the rows
                // the page above it left, so the page above is untouched.
                if (readerSeamJoin && Configuration::getConfiguration().getWebtoonRecutOnSeam() &&
                    joinReaderSeamPage(newStart, page - 1)) {
                    // The table now ends at the joined page: there is nothing left
                    // to cut on this run.
                    webtoonRunDirty[newStart] = false;
                    mergedReaderJoin = true;
                }
            }
            webtoonRunSlices[page].clear();
            webtoonRunAutomatic[page].clear();
            webtoonRunAutomaticOrigins[page].clear();
            webtoonRunOrigins[page].clear();
            webtoonRunRejections[page].clear();
            webtoonSliceCounts[page] = mergedReaderJoin ? 0 : 1;
            webtoonRunTableLast[page] = -1;
            webtoonRunWindowRow[page] = 0;
            webtoonRunDirty[page] = false;
            continue;
        }
        if (!isRunStart) {
            continue;
        }
        const int runLast = lastOf.at(page);
        const int wasLast = webtoonRunLast.value(page, -1);
        if (!wasRunStart || runLast != wasLast) {
            if (webtoonRunTableLast.value(page, -1) > runLast) {
                // The run lost its tail: a seam no longer joins it. The pages
                // above the new end belong to another run now and are cut there.
                // The pages below it were already shown and stay frozen; only the
                // slices that reached past the new end
                // are dropped.
                QVector<Webtoon::BandedSlice> &slices = webtoonRunSlices[page];
                QVector<Webtoon::SliceOrigin> &origins = webtoonRunOrigins[page];
                while (!slices.isEmpty() &&
                       (slices.last().bands.isEmpty() || slices.last().bands.last().sourcePage > runLast)) {
                    slices.removeLast();
                    if (!origins.isEmpty()) {
                        origins.removeLast();
                    }
                }
                QVector<Webtoon::BandedSlice> &automatic = webtoonRunAutomatic[page];
                while (!automatic.isEmpty() &&
                       (automatic.last().bands.isEmpty() || automatic.last().bands.last().sourcePage > runLast)) {
                    automatic.removeLast();
                    if (!webtoonRunAutomaticOrigins[page].isEmpty()) {
                        webtoonRunAutomaticOrigins[page].removeLast();
                    }
                }
                webtoonRunTableLast[page] = slices.isEmpty()
                        ? -1
                        : qMin(webtoonRunTableLast.value(page, -1), slices.last().bands.last().sourcePage);
                if (!slices.isEmpty()) {
                    const Webtoon::Slice &band = slices.last().bands.last();
                    webtoonRunWindowRow[page] = webtoonRowOfPage(page, band.sourcePage) + band.bottom;
                } else {
                    webtoonRunWindowRow[page] = 0;
                }
            }
            webtoonRunDirty[page] = true;
        }
        for (int member = page + 1; member <= runLast; ++member) {
            webtoonSliceCounts[member] = 0;
        }
    }

    webtoonRunFirst = std::move(firstOf);
    webtoonRunLast = std::move(lastOf);

    // The switch the reader has: a run whose seam changed after it was published
    // is cut again from its first page, once, so the pages match the measurement
    // that replaced the guess. Off keeps every page that was shown; the pages
    // above the seam then keep a boundary the measurement no longer makes.
    if (!changedPairs.isEmpty()) {
        if (Configuration::getConfiguration().getWebtoonRecutOnSeam()) {
            for (const int pair : std::as_const(changedPairs)) {
                const int runStart = webtoonRunFirst.value(pair, -1);
                if (runStart < 0 || webtoonRunFirst.value(runStart, -1) != runStart) {
                    continue;
                }
                webtoonRunSlices[runStart].clear();
                webtoonRunAutomatic[runStart].clear();
                webtoonRunOrigins[runStart].clear();
                webtoonRunRejections[runStart].clear();
                webtoonRunTableLast[runStart] = -1;
                webtoonRunWindowRow[runStart] = 0;
                webtoonRunDirty[runStart] = true;
            }
        }
    }
    webtoonPublishedSeams = webtoonEffectiveSeams;
}

int Render::webtoonRowOfPage(int runStart, int sourcePage) const
{
    int row = 0;
    for (int page = qMax(0, runStart); page < sourcePage && page < webtoonShapes.size(); ++page) {
        row += webtoonShapes.at(page).height;
    }
    return row;
}

int Render::webtoonPageAt(int runStart, int runRow, int *row) const
{
    int top = 0;
    const int last = webtoonRunLast.value(runStart, runStart);
    for (int page = runStart; page <= last; ++page) {
        const int height = webtoonSizes.value(page).height();
        if (height <= 0) {
            break;
        }
        if (runRow < top + height) {
            if (row != nullptr) {
                *row = runRow - top;
            }
            return page;
        }
        top += height;
    }
    if (row != nullptr) {
        *row = qMax(0, runRow - top);
    }
    return last;
}

bool Render::adoptWebtoonCutTable(const Webtoon::State &state)
{
    if (!webtoonDetected || !webtoonSlicingEnabled || state.table.isEmpty()) {
        return false;
    }
    // The settings are the other half of "the same table": a page cut at a
    // different height or with a different margin is a different page, and the
    // file records the ones it was cut with (I27).
    const Webtoon::SliceSettings mine = webtoonSliceSettings();
    const Webtoon::SliceSettings theirs = state.tableSettings;
    const auto same = [](qreal a, qreal b) { return qAbs(a - b) <= 1e-6; };
    if (!same(mine.maxPageAspect, theirs.maxPageAspect) || !same(mine.minPanelAspect, theirs.minPanelAspect) ||
        mine.gapMode != theirs.gapMode || mine.gapMarginMode != theirs.gapMarginMode ||
        mine.gapMarginPixels != theirs.gapMarginPixels || !same(mine.gapMarginPercent, theirs.gapMarginPercent) ||
        !same(mine.widthTolerance, theirs.widthTolerance) ||
        !same(mine.dialogueOvershoot, theirs.dialogueOvershoot)) {
        return false;
    }

    buildWebtoonRuns();
    if (!Webtoon::cutTableFitsPages(state.table, webtoonSizes)) {
        return false;
    }

    // Which virtual pages belong to which run, decided before anything is
    // installed: a table that does not cover every run of this book is refused,
    // and a refusal has to leave the runs exactly as they were, or the caller's
    // fallback would find them cleared and never cut.
    QVector<QVector<int>> pagesOfRun(webtoonShapes.size());
    for (int index = 0; index < state.table.size(); ++index) {
        const int run = webtoonRunStart(state.table.at(index).firstPage());
        if (run < 0 || webtoonRunFirst.value(run, -1) != run) {
            // A virtual page that does not open on a page of a run the seams of
            // this book build: the table describes another run structure.
            return false;
        }
        pagesOfRun[run].append(index);
    }
    for (int run = 0; run < webtoonShapes.size(); ++run) {
        if (webtoonRunFirst.value(run, -1) == run && pagesOfRun.at(run).isEmpty()) {
            // A run the table does not cover: it cannot be the book's table.
            return false;
        }
    }

    // From here the table is installed: an adopted table replaces the whole book,
    // so nothing cut before it may survive beside it.
    for (int run = 0; run < webtoonShapes.size(); ++run) {
        if (webtoonRunFirst.value(run, -1) != run) {
            continue;
        }
        webtoonRunSlices[run].clear();
        webtoonRunAutomatic[run].clear();
        webtoonRunAutomaticOrigins[run].clear();
        webtoonRunOrigins[run].clear();
        webtoonRunRejections[run].clear();
        webtoonRunTableLast[run] = -1;
        webtoonRunWindowRow[run] = 0;
        webtoonRunDirty[run] = false;
        webtoonSliceCounts[run] = 0;
        for (int member = run + 1; member <= webtoonRunLast.value(run, run); ++member) {
            webtoonSliceCounts[member] = 0;
        }
    }

    for (int run = 0; run < webtoonShapes.size(); ++run) {
        if (webtoonRunFirst.value(run, -1) != run) {
            continue;
        }
        for (const int index : std::as_const(pagesOfRun[run])) {
            const Webtoon::BandedSlice &page = state.table.at(index);
            webtoonRunSlices[run].append(page);
            webtoonRunAutomatic[run].append(page);
            if (index < state.tableOrigins.size()) {
                webtoonRunOrigins[run].append(state.tableOrigins.at(index));
                webtoonRunAutomaticOrigins[run].append(state.tableOrigins.at(index));
            } else {
                webtoonRunOrigins[run].append(Webtoon::SliceOrigin());
                webtoonRunAutomaticOrigins[run].append(Webtoon::SliceOrigin());
            }
        }
        const Webtoon::BandedSlice &last = webtoonRunSlices.at(run).last();
        const Webtoon::Slice &band = last.bands.last();
        // The rows of a run are the pages of the run one after the other, so the
        // end of its table is the strip row of the last band's bottom.
        const int end = webtoonRowOfPage(run, band.sourcePage) + band.bottom;
        webtoonRunTableLast[run] = end;
        // Published on arrival (I11): the frozen row sits at the end of the run,
        // so nothing measured later re-cuts a page the reader has seen.
        webtoonRunWindowRow[run] = end;
        webtoonSliceCounts[run] = qMax(1, webtoonRunSlices.at(run).size());
        webtoonRunDirty[run] = false;
    }

    rebuildWebtoonNumbering();
    webtoonTableAdopted = true;
    webtoonTableMeasurementAsked = false;
    webtoonCutPending = false;
    return true;
}

bool Render::isWebtoonCutTableFinal() const
{
    if (!isWebtoonActive() || webtoonCutPending) {
        return false;
    }
    return webtoonTableAdopted || isWebtoonComplete();
}

void Render::rebuildWebtoonRun(int runStart)
{
    if (runStart < 0 || runStart >= webtoonShapes.size() ||
        webtoonRunFirst.value(runStart, -1) != runStart) {
        return;
    }
    webtoonRunDirty[runStart] = false;
    const bool fromStart = webtoonRunRecutFromStart.remove(runStart);
    const int runLast = webtoonRunLast.value(runStart, runStart);

    QVector<Webtoon::BandedSlice> &table = webtoonRunSlices[runStart];
    QVector<Webtoon::BandedSlice> &automaticTable = webtoonRunAutomatic[runStart];
    QVector<Webtoon::SliceOrigin> &automaticOriginTable = webtoonRunAutomaticOrigins[runStart];
    QVector<Webtoon::SliceOrigin> &originTable = webtoonRunOrigins[runStart];
    QVector<Webtoon::RejectedCut> &rejectionTable = webtoonRunRejections[runStart];
    const auto sliceTop = [this, runStart](const Webtoon::BandedSlice &slice) {
        const Webtoon::Slice &band = slice.bands.first();
        return webtoonRowOfPage(runStart, band.sourcePage) + band.top;
    };
    const auto sliceBottom = [this, runStart](const Webtoon::BandedSlice &slice) {
        const Webtoon::Slice &band = slice.bands.last();
        return webtoonRowOfPage(runStart, band.sourcePage) + band.bottom;
    };

    // Where the published part ends, as a row of the run. This row is frozen: the
    // pages above it are the ones the reader has been shown, and nothing measured
    // later re-cuts them. A run marked for a full cut starts at its first row
    // instead: the rule under the whole table changed.
    int row = fromStart ? 0 : qMax(0, webtoonRunWindowRow.value(runStart, 0));
    // A rotation, a manual split or a setting change lowers the row. The slices the
    // new row falls in are cut again from their own top, not from the row: a page
    // cut in two at its middle starts at its top, and cutting from the middle would
    // leave the first half on the old slice. Only whole slices above the row stay.
    const int targetRow = row;
    while (!table.isEmpty() && sliceBottom(table.last()) > targetRow) {
        row = sliceTop(table.last());
        table.removeLast();
        if (!originTable.isEmpty()) {
            originTable.removeLast();
        }
    }
    while (!automaticTable.isEmpty() && !automaticTable.last().bands.isEmpty() &&
           sliceBottom(automaticTable.last()) > targetRow) {
        automaticTable.removeLast();
        if (!automaticOriginTable.isEmpty()) {
            automaticOriginTable.removeLast();
        }
    }
    // A top edge dragged up asks for a row above the top of the slice it trims:
    // the rows between that row and the slice are not on any page of the table
    // any more, so the cut has to start at the row the reader asked for. Starting
    // at the old slice top would leave them dropped.
    row = qMin(row, targetRow);

    int lastCutPage = fromStart ? -1 : webtoonRunTableLast.value(runStart, -1);
    cutWebtoonRun(runStart, row, table, automaticTable, automaticOriginTable, originTable, rejectionTable, &row,
                  &lastCutPage);
    webtoonRunTableLast[runStart] = lastCutPage;

    joinDisabledWebtoonCuts(runStart);
    // The reader's seam joins are page boundaries on this table, applied after
    // the cut: the slicer cut the file pages the way the machine had them, so a
    // page above a join never moves when the reader joins the one below it.
    if (Configuration::getConfiguration().getWebtoonRecutOnSeam()) {
        for (int pair = runStart; pair < runLast; ++pair) {
            if (webtoonSeamOverrides.value(pair, -1) == 1) {
                joinReaderSeamPage(runStart, pair);
            }
        }
    }

    webtoonRunWindowRow[runStart] = row;
    webtoonSliceCounts[runStart] = qMax(1, table.size());
    for (int member = runStart + 1; member <= runLast; ++member) {
        webtoonSliceCounts[member] = 0;
    }
}

bool Render::joinReaderSeamPage(int runStart, int pair)
{
    if (runStart < 0 || runStart >= webtoonRunSlices.size()) {
        return false;
    }
    QVector<Webtoon::BandedSlice> &table = webtoonRunSlices[runStart];
    QVector<Webtoon::BandedSlice> &automatic = webtoonRunAutomatic[runStart];
    QVector<Webtoon::SliceOrigin> &origins = webtoonRunOrigins[runStart];
    QVector<Webtoon::SliceOrigin> &automaticOrigins = webtoonRunAutomaticOrigins[runStart];
    // The page that ends the file page above the seam and the page that opens the
    // file page below it. The pair is found by its bands, not by an index: a page
    // may hold several bands, and the fold of the page above is not touched.
    const auto boundary = [pair](const QVector<Webtoon::BandedSlice> &pages) {
        for (int index = 0; index + 1 < pages.size(); ++index) {
            if (pages.at(index).bands.isEmpty() || pages.at(index + 1).bands.isEmpty()) {
                continue;
            }
            if (pages.at(index).bands.last().sourcePage == pair &&
                pages.at(index + 1).bands.first().sourcePage == pair + 1) {
                return index;
            }
        }
        return -1;
    };
    const int upper = boundary(table);
    const int upperAutomatic = boundary(automatic);
    if (upper < 0 || upperAutomatic < 0) {
        return false;
    }
    table[upper].bands += table.at(upper + 1).bands;
    table.removeAt(upper + 1);
    if (upper + 1 < origins.size()) {
        origins.removeAt(upper + 1);
    }
    automatic[upperAutomatic].bands += automatic.at(upperAutomatic + 1).bands;
    automatic.removeAt(upperAutomatic + 1);
    if (upperAutomatic + 1 < automaticOrigins.size()) {
        automaticOrigins.removeAt(upperAutomatic + 1);
    }
    webtoonSliceCounts[runStart] = qMax(1, table.size());
    return true;
}

void Render::joinDisabledWebtoonCuts(int runStart)
{
    if (runStart < 0 || runStart >= webtoonRunSlices.size() || webtoonUserMarks.disabledCuts.isEmpty()) {
        return;
    }

    QVector<Webtoon::BandedSlice> &table = webtoonRunSlices[runStart];
    QVector<Webtoon::SliceOrigin> &originTable = webtoonRunOrigins[runStart];
    QVector<Webtoon::BandedSlice> merged;
    QVector<Webtoon::SliceOrigin> mergedOrigins;
    merged.reserve(table.size());
    mergedOrigins.reserve(table.size());
    for (int index = 0; index < table.size(); ++index) {
        const Webtoon::BandedSlice &page = table.at(index);
        if (!page.bands.isEmpty() && !merged.isEmpty() && !merged.last().bands.isEmpty()) {
            const Webtoon::Slice &lower = page.bands.first();
            const Webtoon::Slice &upper = merged.last().bands.last();
            if (Webtoon::isDisabledBoundary(webtoonUserMarks, lower.sourcePage, lower.top) ||
                Webtoon::isDisabledBoundary(webtoonUserMarks, upper.sourcePage, upper.bottom)) {
                if (upper.sourcePage == lower.sourcePage && upper.bottom == lower.top) {
                    merged.last().bands.last().bottom = lower.bottom;
                    for (int band = 1; band < page.bands.size(); ++band) {
                        merged.last().bands.append(page.bands.at(band));
                    }
                } else {
                    merged.last().bands += page.bands;
                }
                // The page below the cut is not a page any more: its origin goes
                // with it, exactly like the origins of a manual join.
                continue;
            }
        }
        merged.append(page);
        mergedOrigins.append(originTable.value(index));
    }
    if (merged.size() != table.size()) {
        table = merged;
        originTable = mergedOrigins;
    }
}

void Render::cutWebtoonRun(int runStart, int startRow, QVector<Webtoon::BandedSlice> &slices,
                           QVector<Webtoon::BandedSlice> &automaticTable, QVector<Webtoon::SliceOrigin> &automaticOrigins,
                           QVector<Webtoon::SliceOrigin> &origins, QVector<Webtoon::RejectedCut> &rejections,
                           int *endRow, int *lastPage) const
{
    if (runStart < 0 || runStart >= webtoonShapes.size()) {
        return;
    }
    const int runLast = webtoonRunLast.value(runStart, runStart);

    const auto sliceBottom = [this, runStart](const Webtoon::BandedSlice &slice) {
        const Webtoon::Slice &band = slice.bands.last();
        return webtoonRowOfPage(runStart, band.sourcePage) + band.bottom;
    };

    Webtoon::SliceSettings settings = webtoonSliceSettings();

    // The reader's own cuts are applied to the pages below, not inside the
    // slicer: this parameter is what the offline gate and a stored state still
    // know, and this reader has none to give it.
    const QVector<QPoint> noForcedSplits;

    int row = qMax(0, startRow);

    // The page a row falls in, or the last page of the run for a row past its end.
    const auto pageAtRow = [this, runStart, runLast](int at) {
        int page = runStart;
        int top = 0;
        for (; page <= runLast; ++page) {
            const int height = webtoonShapes.at(page).height;
            if (height > 0 && top + height > at) {
                return page;
            }
            top += height;
        }
        return runLast;
    };

    // A seam the reader joined is a page boundary for the cut as well: the two
    // file pages were cut as separate runs before the join, and they are cut the
    // same way again, so the pages above the join never move. The two pages are
    // joined on the table afterwards (`joinReaderSeamPage`).
    const auto segmentStart = [this, runStart](int page) {
        for (int pair = page - 1; pair >= runStart; --pair) {
            if (webtoonSeamOverrides.value(pair, -1) == 1) {
                return pair + 1;
            }
        }
        return runStart;
    };
    const auto segmentLast = [this, runLast](int page) {
        for (int pair = page; pair < runLast; ++pair) {
            if (webtoonSeamOverrides.value(pair, -1) == 1) {
                return pair;
            }
        }
        return runLast;
    };

    // One page at a time, with the page above and the page below as the only
    // context: the cut of a page is f(the row above it, page - 1, page, page + 1).
    // That window is what makes the cut stable: the same three pages always give
    // the same result, whether the rest of the book is measured or not, and
    // whether the page is cut while reading or in one pass over a stored
    // measurement. The loop stops at the first page it cannot cut yet, and the
    // next rebuild resumes there.
    // Whether the run carries anything drawn below `at`. The page rule never makes
    // a page out of nothing but blank, and the loop here has to ask the same
    // question: after the last drawing, the blank tail of the run is not a page.
    const auto hasContentBelow = [this, runStart](int at, int fromPage, int toPage) {
        int top = webtoonRowOfPage(runStart, fromPage);
        for (int page = fromPage; page <= toPage; ++page) {
            const int height = webtoonShapes.at(page).height;
            const int from = qMax(at, top);
            const int to = top + height;
            if (to > from) {
                int outside = to - from;
                for (const Webtoon::Gap &gap : webtoonGaps.value(page)) {
                    outside -= qMax(0, qMin(to, top + gap.bottom) - qMax(from, top + gap.top));
                }
                if (outside > 0) {
                    return true;
                }
            }
            top = to;
        }
        return false;
    };

    int cutPage = pageAtRow(row);
    while (cutPage <= runLast) {
        if (!webtoonContentMeasured.value(cutPage, false)) {
            break;
        }
        const int segmentFirst = segmentStart(cutPage);
        const int segmentEnd = segmentLast(cutPage);
        // A first cut of a run still makes the page of a blank one (a chapter
        // break); after that, a tail of nothing but blank is not a page. A blank
        // tail at the end of a segment is not the end of the run: the file page
        // below the reader's join starts a segment of its own, at its own top.
        if (row > 0 && !hasContentBelow(row, cutPage, qMin(segmentEnd, cutPage + 1))) {
            if (segmentEnd < runLast) {
                const int next = segmentEnd + 1;
                row = webtoonRowOfPage(runStart, next);
                cutPage = next;
                continue;
            }
            break;
        }
        // The page is published only when everything its cut reads is measured:
        // itself, the page below it (a fold into it, and the seam), and the page
        // above it inside the run. An unknown seam reads as a break, and a page
        // cut on that reading has been shown; this is where the wait sits.
        if (!webtoonPageWindowReady(runStart, runLast, cutPage)) {
            break;
        }
        const bool hasContext = cutPage > segmentFirst;
        const int first = hasContext ? cutPage - 1 : cutPage;
        const int last = qMin(segmentEnd, cutPage + 1);

        // The balloons and the column signature of the window. Only its pages are
        // copied; the vectors are shared, not deep-copied.
        QVector<Webtoon::PageArtwork> artwork(qMax(0, last + 1));
        for (int page = first; page <= last; ++page) {
            artwork[page].balloons = webtoonBalloons.value(page);
            artwork[page].textLines = webtoonTextLines.value(page);
            artwork[page].structure = webtoonStructure.value(page);
            artwork[page].paper = webtoonPaper.value(page);
            artwork[page].fill = webtoonFill.value(page);
            artwork[page].dominant = webtoonDominant.value(page);
            artwork[page].neutral = webtoonNeutral.value(page);
            artwork[page].tone = webtoonTone.value(page, 0);
            artwork[page].toneShare = webtoonToneShare.value(page);
            artwork[page].frameInk = webtoonFrameInk.value(page);
            artwork[page].inkBins = webtoonInkBins.value(page);
        }

        QVector<Webtoon::SliceOrigin> cutOrigins;
        QVector<Webtoon::RejectedCut> cutRejections;
        const int base = webtoonRowOfPage(runStart, first);
        const int startRow = qMax(0, row - base);
        const QVector<Webtoon::BandedSlice> cut = Webtoon::sliceRun(
                webtoonSizes, webtoonGaps, webtoonQuiet, webtoonDominant, webtoonDominantPair, webtoonNeutral,
                webtoonCutSeams, noForcedSplits, first, last, startRow, settings, &cutOrigins,
                &cutRejections, artwork, webtoonAuditGaps, nullptr, webtoonInk, webtoonInkScale);
        if (cut.isEmpty()) {
            break;
        }

        const Webtoon::BandedSlice automatic = cut.first();
        if (automatic.bands.isEmpty()) {
            break;
        }
        const int autoBottom = sliceBottom(automatic);
        if (autoBottom <= row) {
            break;
        }
        automaticTable.append(automatic);
        automaticOrigins.append(cutOrigins.value(0));
        ++webtoonCutsMade;
        webtoonRowsCut += qMax(0, autoBottom - row);
        appendWebtoonAutomaticSlice(runStart, automatic, cutOrigins.value(0), &slices, &origins);

        // The rejections of the part that is cut again are replaced; the ones
        // above it still describe pages that were not cut again. The slicer
        // measures its rows from `first`, the table keeps them from the top of
        // the run, so they stay comparable between rebuilds.
        for (Webtoon::RejectedCut &rejection : cutRejections) {
            rejection.row += base;
            rejection.wanted += base;
        }
        rejections.erase(std::remove_if(rejections.begin(), rejections.end(),
                                        [row](const Webtoon::RejectedCut &rejection) {
                                            return rejection.row >= row;
                                        }),
                         rejections.end());
        rejections += cutRejections;

        row = autoBottom;
        if (lastPage != nullptr) {
            *lastPage = cutPage;
        }
        cutPage = pageAtRow(row);
    }

    if (endRow != nullptr) {
        *endRow = row;
    }
}

// The reader's own layer is applied to the page the machine made. The automatic
// table is not changed: a line splits a band, a dropped range removes its rows,
// and the hand joins are sought on the pieces. Called by the cut and by a layer
// edit, so both produce the same table.
void Render::appendWebtoonAutomaticSlice(int runStart, const Webtoon::BandedSlice &automatic,
                                         const Webtoon::SliceOrigin &origin, QVector<Webtoon::BandedSlice> *slices,
                                         QVector<Webtoon::SliceOrigin> *origins) const
{
    if (slices == nullptr || origins == nullptr || automatic.bands.isEmpty()) {
        return;
    }
    const QVector<Webtoon::BandedSlice> pieces = Webtoon::applyUserLayer({ automatic }, webtoonUserMarks, webtoonSizes);
    const int autoTopPage = automatic.bands.first().sourcePage;
    const int autoTopRow = automatic.bands.first().top;

    // The first piece of the automatic slice is the one whose top is the row the
    // machine cut at. A join across a file boundary can put the padding of the
    // page above at the top of the piece, and dropping it as blank must not turn
    // the machine's page into a manual one in the table.
    const bool firstPieceAtMachineTop = !pieces.isEmpty() && !pieces.first().bands.isEmpty() &&
            pieces.first().bands.first().sourcePage == autoTopPage &&
            pieces.first().bands.first().top == autoTopRow;

    // A re-cut that starts inside a compressed blank can hand back a band that is
    // nothing but that blank. It is not a page, and inside a joined slice it is
    // the white strip the reader saw between two drawings (D13). A band the reader
    // asked to keep is left alone: `webtoonBandIsBlank` answers for them.
    QVector<Webtoon::BandedSlice> pages;
    pages.reserve(pieces.size());
    for (Webtoon::BandedSlice piece : pieces) {
        for (int band = 0; band < piece.bands.size();) {
            const Webtoon::Slice &slice = piece.bands.at(band);
            if (webtoonBandIsBlank(slice.sourcePage, slice.top, slice.bottom)) {
                piece.bands.removeAt(band);
                continue;
            }
            ++band;
        }
        if (!piece.bands.isEmpty()) {
            pages.append(piece);
        }
    }

    for (int pieceIndex = 0; pieceIndex < pages.size(); ++pieceIndex) {
        const Webtoon::BandedSlice &page = pages.at(pieceIndex);
        if (page.bands.isEmpty()) {
            continue;
        }
        // The pages the reader joined by hand are one page again. The cut is
        // still made, so the piece is put back together with the one above it
        // here, on the drawing rather than on a slice number. A mark can name
        // any piece, not only the first one an automatic slice produced: taking
        // a fold apart or drawing a line splits one automatic slice into pieces
        // (R15, W109).
        bool merge = false;
        if (!slices->isEmpty() && !slices->last().bands.isEmpty()) {
            const Webtoon::Slice &band = page.bands.first();
            for (const QPoint &mark : std::as_const(webtoonManualJoins)) {
                if (mark.x() == band.sourcePage && qAbs(mark.y() - band.top) <= Webtoon::kQuietBandRows) {
                    merge = true;
                    break;
                }
            }
        }
        // A keep that names the blank between this piece and the one above is
        // the reader asking for those rows back. The automatic cut made two
        // pages of one page's pieces; the keep makes one page again, and the
        // rest of this piece's bands (a joined page) follow it.
        bool absorbed = false;
        if (!merge && !slices->isEmpty() && !slices->last().bands.isEmpty() &&
            !webtoonUserMarks.keeps.isEmpty()) {
            Webtoon::Slice &above = slices->last().bands.last();
            const Webtoon::Slice &below = page.bands.first();
            if (above.sourcePage == below.sourcePage && above.bottom < below.top) {
                for (const Webtoon::UserKeep &keep : std::as_const(webtoonUserMarks.keeps)) {
                    if (keep.page == below.sourcePage && keep.top <= above.bottom && keep.bottom >= below.top) {
                        above.bottom = below.bottom;
                        for (int index = 1; index < page.bands.size(); ++index) {
                            slices->last().bands.append(page.bands.at(index));
                        }
                        absorbed = true;
                        break;
                    }
                }
            }
        }
        if (merge) {
            Webtoon::BandedSlice &above = slices->last();
            const Webtoon::Slice &lower = page.bands.first();
            Webtoon::Slice &upper = above.bands.last();
            bool keptGap = false;
            if (upper.sourcePage == lower.sourcePage && upper.bottom < lower.top) {
                for (const Webtoon::UserKeep &keep : std::as_const(webtoonUserMarks.keeps)) {
                    if (keep.page == lower.sourcePage && keep.top <= upper.bottom && keep.bottom >= lower.top) {
                        upper.bottom = lower.bottom;
                        for (int index = 1; index < page.bands.size(); ++index) {
                            above.bands.append(page.bands.at(index));
                        }
                        keptGap = true;
                        break;
                    }
                }
            }
            if (keptGap) {
                continue;
            }
            // A line splits one drawing in two: the two pieces touch at the
            // same row and are one band again, not two bands with no blank.
            if (upper.sourcePage == lower.sourcePage && upper.bottom == lower.top) {
                upper.bottom = lower.bottom;
                for (int index = 1; index < page.bands.size(); ++index) {
                    above.bands.append(page.bands.at(index));
                }
            } else {
                above.bands += page.bands;
            }
            continue;
        }
        if (absorbed) {
            continue;
        }
        slices->append(page);
        const bool startsAtMachineCut = page.bands.first().sourcePage == autoTopPage &&
                page.bands.first().top == autoTopRow;
        if (startsAtMachineCut || (pieceIndex == 0 && firstPieceAtMachineTop)) {
            origins->append(origin);
        } else {
            Webtoon::SliceOrigin piece;
            piece.rule = Webtoon::CutRule::Manual;
            piece.folded = false;
            piece.top = webtoonRowOfPage(runStart, page.bands.first().sourcePage) + page.bands.first().top;
            piece.bottom = webtoonRowOfPage(runStart, page.bands.last().sourcePage) + page.bands.last().bottom;
            origins->append(piece);
        }
    }
}

// The pages the reader reads, rebuilt from the pages the machine cut, without
// cutting anything again. A reader's mark never changes the machine's cut, so an
// edit inside a run is a pass over the pages of that run, not a pass of the
// slicer over the book.
void Render::rebuildWebtoonRunFromAutomatic(int runStart)
{
    if (runStart < 0 || runStart >= webtoonShapes.size() || webtoonRunFirst.value(runStart, -1) != runStart) {
        return;
    }
    ++webtoonRunRebuildsMade;
    const QVector<Webtoon::BandedSlice> &automatic = webtoonRunAutomatic.at(runStart);
    const QVector<Webtoon::SliceOrigin> &automaticOrigins = webtoonRunAutomaticOrigins.at(runStart);
    QVector<Webtoon::BandedSlice> &table = webtoonRunSlices[runStart];
    QVector<Webtoon::SliceOrigin> &origins = webtoonRunOrigins[runStart];

    table.clear();
    origins.clear();
    table.reserve(automatic.size());
    origins.reserve(automatic.size());
    for (int index = 0; index < automatic.size(); ++index) {
        appendWebtoonAutomaticSlice(runStart, automatic.at(index), automaticOrigins.value(index), &table, &origins);
    }
    joinDisabledWebtoonCuts(runStart);

    webtoonSliceCounts[runStart] = qMax(1, table.size());
    const int runLast = webtoonRunLast.value(runStart, runStart);
    for (int member = runStart + 1; member <= runLast; ++member) {
        webtoonSliceCounts[member] = 0;
    }
}

void Render::invalidateWebtoonRuns()
{
    // A book that came with a table and no measurement has nothing to re-cut
    // from (I27). The edit asks for the measurement instead of cutting the book
    // from the grid, which would replace pages the reader has seen and was not
    // asked about; the table stays on screen until the measurement knows enough
    // to cut it again.
    if (webtoonTableAdopted && !webtoonContentComplete()) {
        webtoonTableMeasurementAsked = true;
        sampleWebtoonJoins();
        sampleWebtoonContent();
        return;
    }
    webtoonAllRunsDirty = true;
}

void Render::markWebtoonRunsDirty(bool fromStart)
{
    if (!webtoonDetected || !webtoonSlicingEnabled) {
        return;
    }
    // A page that stopped being the first of a run cannot be cut from its first
    // row any more: its rows belong to the run that took it over.
    QSet<int> starts;
    starts.reserve(webtoonShapes.size());
    for (int page = 0; page < webtoonShapes.size(); ++page) {
        if (webtoonRunFirst.value(page, -1) != page) {
            continue;
        }
        starts.insert(page);
        if (page < webtoonRunDirty.size()) {
            webtoonRunDirty[page] = true;
        }
        if (fromStart) {
            webtoonRunRecutFromStart.insert(page);
        }
    }
    webtoonRunRecutFromStart.intersect(starts);
}

void Render::scheduleWebtoonRebuild()
{
    if (webtoonRebuildPending) {
        return;
    }
    webtoonRebuildPending = true;
    QTimer::singleShot(0, this, &Render::runScheduledWebtoonRebuild);
}

void Render::kickWebtoonSweep()
{
    if (!webtoonDetected || !webtoonSlicingEnabled) {
        return;
    }
    // The clocks start now, not on every kick: a kick that produces nothing must
    // not look like progress, or a stuck sweep is never replaced (H36).
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    if (webtoonSeamSweepProgressAt <= 0) {
        webtoonSeamSweepProgressAt = now;
    }
    if (webtoonContentSweepProgressAt <= 0) {
        webtoonContentSweepProgressAt = now;
    }
    sampleWebtoonJoins();
    sampleWebtoonContent();
}

void Render::noteWebtoonSweepAnswer(qint64 *clock)
{
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    if (clock != nullptr) {
        *clock = now;
    }
    ++webtoonSweepWorkDone;
    if (webtoonSweepRateAt <= 0) {
        webtoonSweepRateAt = now;
        webtoonSweepRateWorkAt = webtoonSweepWorkDone;
        return;
    }
    const qint64 elapsed = now - webtoonSweepRateAt;
    if (elapsed < 1000) {
        return;
    }
    // A window of a second or more: shorter ones say more about the scheduler
    // than about the sweep.
    const qreal perMinute = (webtoonSweepWorkDone - webtoonSweepRateWorkAt) * 60000.0 / elapsed;
    webtoonSweepRate = webtoonSweepRate <= 0.0 ? perMinute : webtoonSweepRate * 0.6 + perMinute * 0.4;
    webtoonSweepRateAt = now;
    webtoonSweepRateWorkAt = webtoonSweepWorkDone;
}

void Render::setWebtoonSweepPaused(bool paused)
{
    if (webtoonSweepPausedByReader == paused) {
        return;
    }
    webtoonSweepPausedByReader = paused;
    if (!isWebtoonSweepPaused()) {
        // The clocks were left where the sweep stopped: a pause longer than the
        // watchdog's patience would otherwise drop the jobs this very call asks
        // for.
        const qint64 now = QDateTime::currentMSecsSinceEpoch();
        webtoonSeamSweepProgressAt = now;
        webtoonContentSweepProgressAt = now;
        kickWebtoonSweep();
    }
    emit webtoonProgressChanged();
}

void Render::setWebtoonSweepSuspended(bool suspended)
{
    if (webtoonSweepSuspendedByEditor == suspended) {
        return;
    }
    webtoonSweepSuspendedByEditor = suspended;
    if (!isWebtoonSweepPaused()) {
        const qint64 now = QDateTime::currentMSecsSinceEpoch();
        webtoonSeamSweepProgressAt = now;
        webtoonContentSweepProgressAt = now;
        // Leaving the manual cut: the page the reader just saved gets a moment
        // before the rest of the book is measured again. The page on screen and
        // its neighbours keep their foreground measurement; only the book-wide
        // walk waits, so the next page turn does not queue behind it (W127).
        holdWebtoonSweep(kWebtoonSweepHoldMs);
        kickWebtoonSweep();
    }
    emit webtoonProgressChanged();
}

bool Render::isWebtoonSweepHeld() const
{
    return webtoonSweepHoldUntil > 0 && QDateTime::currentMSecsSinceEpoch() < webtoonSweepHoldUntil;
}

void Render::holdWebtoonSweep(int ms)
{
    if (ms <= 0) {
        return;
    }
    webtoonSweepHoldUntil = qMax(webtoonSweepHoldUntil, QDateTime::currentMSecsSinceEpoch() + ms);
    scheduleWebtoonSweepKick();
}

void Render::scheduleWebtoonSweepKick()
{
    if (webtoonSweepKickScheduled) {
        return;
    }
    webtoonSweepKickScheduled = true;
    const qint64 wait = qMax<qint64>(0, webtoonSweepHoldUntil - QDateTime::currentMSecsSinceEpoch()) + 20;
    QTimer::singleShot(int(wait), this, [this] {
        webtoonSweepKickScheduled = false;
        if (isWebtoonSweepHeld()) {
            // Extended while the timer ran: wait for the new end.
            scheduleWebtoonSweepKick();
            return;
        }
        kickWebtoonSweep();
    });
}

qint64 Render::webtoonSweepIdleMs() const
{
    if (webtoonSeamSweepProgressAt <= 0 && webtoonContentSweepProgressAt <= 0) {
        return 0;
    }
    const qint64 last = qMax(webtoonSeamSweepProgressAt, webtoonContentSweepProgressAt);
    return qMax<qint64>(0, QDateTime::currentMSecsSinceEpoch() - last);
}

void Render::checkWebtoonSweepWatchdog()
{
    if (!isWebtoonActive() || isWebtoonComplete() || !webtoonSlicingEnabled) {
        return;
    }
    if (!webtoonSourceLoadingFinished) {
        // The sweep is not stuck: it is waiting for the loader, and the loader is
        // the one doing the work. `imagesLoaded` kicks it.
        return;
    }
    if (isWebtoonSweepPaused()) {
        // Stopped on purpose: there is nothing to rescue.
        return;
    }
    const bool contentLeft = !webtoonContentComplete();
    const bool seamsLeft = !webtoonJoinsComplete();
    if (!contentLeft && !seamsLeft) {
        return;
    }
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    if (webtoonSeamSweepProgressAt <= 0) {
        webtoonSeamSweepProgressAt = now;
    }
    if (webtoonContentSweepProgressAt <= 0) {
        webtoonContentSweepProgressAt = now;
    }
    // Each sweep on its own clock: a page measured around the reader must not
    // hide a seam pair that stopped answering, nor the other way round.
    const bool seamsStalled = seamsLeft && now - webtoonSeamSweepProgressAt >= 45000;
    const bool contentStalled = contentLeft && now - webtoonContentSweepProgressAt >= 45000;
    if (!seamsStalled && !contentStalled) {
        return;
    }

    // A sweep that asked a worker and never heard back would keep its counter
    // still for the rest of the session, and the cut table would never be
    // written. Drop the sweep jobs that are in flight and ask again; the other
    // two tiers are left alone.
    if (webtoonScanner != nullptr) {
        webtoonScanner->invalidate(Webtoon::ScanPriority::Sweep);
    }
    bool gaveUp = false;
    if (seamsStalled) {
        webtoonSweepPair = -1;
        for (int pair = 0; pair < webtoonSeamRequested.size(); ++pair) {
            if (webtoonSeams.value(pair, -1) >= 0 || webtoonSeamGivenUp.contains(pair)) {
                continue;
            }
            if (webtoonSeamForeground.value(pair, false) || webtoonSeamPrescan.value(pair, false)) {
                continue;
            }
            if (webtoonSeamRequested.value(pair, false)) {
                // This pair was asked and did not answer again. After a few
                // tries it is settled, so one page no worker can measure cannot
                // keep the book incomplete for the whole session (H36).
                const int stalls = webtoonSeamStalls.value(pair, 0) + 1;
                webtoonSeamStalls[pair] = stalls;
                if (stalls >= kWebtoonSeamStalls) {
                    webtoonSeamGivenUp.insert(pair);
                    gaveUp = true;
                }
            }
            webtoonSeamRequested[pair] = false;
        }
        webtoonSeamSweepProgressAt = now;
    }
    if (contentStalled) {
        webtoonSweepPages.clear();
        for (int page = 0; page < webtoonContentRequested.size(); ++page) {
            if (webtoonContentMeasured.value(page, false)) {
                continue;
            }
            if (webtoonContentForeground.value(page, false) || webtoonContentPrescan.value(page, false)) {
                continue;
            }
            webtoonContentRequested[page] = false;
        }
        webtoonContentSweepProgressAt = now;
    }
    if (gaveUp) {
        // The completeness changed without an answer: the table and the file have
        // to be built again the way a measured seam builds them.
        scheduleWebtoonRebuild();
        saveWebtoonState();
        emit webtoonSlicingChanged();
    }
    kickWebtoonSweep();
    emit webtoonProgressChanged();
}

void Render::runScheduledWebtoonRebuild()
{
    webtoonRebuildPending = false;
    if (!webtoonDetected || !hasLoadedComic()) {
        return;
    }

    const QVector<Webtoon::Slice> before = displaySliceBandsOf(currentIndex, currentSliceIndex);
    const bool beforeProvisional = isWebtoonProvisionalView();
    const int anchorPage = before.isEmpty() ? currentIndex : int(before.first().sourcePage);
    const int anchorRow = before.isEmpty() ? 0 : int(before.first().top);

    const bool pending = cutPendingWebtoonRuns(kWebtoonCutSliceMs);
    rebuildWebtoonProvisional();
    const bool restored = applyPendingWebtoonPosition();

    if (restored) {
        invalidate();
        update();
        emit pageChanged(currentIndex);
        emit webtoonSlicingChanged();
    } else {
        // Put the reader back on the row they were looking at. The table can have
        // shrunk under the slice index (a merged run, a seam change, a layer
        // edit) or a provisional table can just have handed the page over to
        // the formal one; in both cases the index is looked up again by the row,
        // never compared by number.
        const bool stillProvisional = isWebtoonProvisionalView();
        int targetPage = anchorPage;
        QVector<Webtoon::Slice> expected;
        bool changed = false;
        if (beforeProvisional && stillProvisional) {
            // Keep the provisional table rooted where it is; its slices may
            // start on a later file page than the root.
            const int found = Webtoon::sliceForRow(webtoonProvisionalSlices, anchorPage, anchorRow);
            const int expectedSlice = found >= 0 ? found : 0;
            expected = displaySliceBandsOf(currentIndex, expectedSlice);
            if (currentSliceIndex != expectedSlice) {
                currentSliceIndex = expectedSlice;
            }
            changed = before != expected;
        } else {
            if (beforeProvisional) {
                // Hand-off to the formal table: stay on the current file page
                // and use the row the slice started on when it started here.
                targetPage = currentIndex;
                const int targetRow = anchorPage == currentIndex ? anchorRow : 0;
                const QVector<Webtoon::BandedSlice> *table = webtoonDisplayTableFor(targetPage);
                int expectedSlice = 0;
                if (table != nullptr) {
                    const int found = Webtoon::sliceForRow(*table, targetPage, targetRow);
                    expectedSlice = found >= 0 ? found : 0;
                }
                expected = displaySliceBandsOf(targetPage, expectedSlice);
                if (targetPage != currentIndex || expectedSlice != currentSliceIndex) {
                    currentIndex = targetPage;
                    currentSliceIndex = expectedSlice;
                }
            } else {
                const QVector<Webtoon::BandedSlice> *table = webtoonDisplayTableFor(targetPage);
                int expectedSlice = 0;
                if (table != nullptr) {
                    const int found = Webtoon::sliceForRow(*table, targetPage, anchorRow);
                    expectedSlice = found >= 0 ? found : 0;
                }
                expected = displaySliceBandsOf(targetPage, expectedSlice);
                if (before != expected && (targetPage != currentIndex || expectedSlice != currentSliceIndex)) {
                    currentIndex = targetPage;
                    currentSliceIndex = expectedSlice;
                }
            }
            changed = before != expected || beforeProvisional != stillProvisional;
        }

        if (changed) {
            invalidate();
            update();
            emit pageChanged(currentIndex);
            emit webtoonSlicingChanged();
        }
    }
    emit webtoonProgressChanged();

    // A still-open book is cut one time slice per event loop turn: the page on
    // screen, the loader and a page turn keep the thread in between.
    if (pending) {
        scheduleWebtoonRebuild();
    }
}

bool Render::cutPendingWebtoonRuns(int budgetMs)
{
    if (!webtoonDetected || !webtoonSlicingEnabled || webtoonShapes.isEmpty()) {
        webtoonCutPending = false;
        return false;
    }

    // The run structure is cheap to rebuild and may have changed since the last
    // turn (a seam was sampled, a page was turned sideways).
    buildWebtoonRuns();
    if (webtoonAllRunsDirty) {
        // The page rule changed: every run is cut again from its first row. The
        // tables stay until their turn, so the reader keeps the pages it was
        // shown instead of whole file pages under slice numbers (H40).
        webtoonAllRunsDirty = false;
        markWebtoonRunsDirty(true);
    }

    const int focus = qBound(0, currentIndex, qMax(0, webtoonShapes.size() - 1));
    // The run that holds the page on screen is cut first, whatever the budget:
    // it is the table the next paint reads.
    const int focusRun = webtoonRunStart(focus);
    if (focusRun >= 0 && webtoonRunDirty.value(focusRun, false)) {
        rebuildWebtoonRun(focusRun);
    }

    QVector<int> starts;
    QVector<bool> pending;
    starts.reserve(webtoonShapes.size());
    pending.reserve(webtoonShapes.size());
    for (int page = 0; page < webtoonShapes.size(); ++page) {
        if (webtoonRunFirst.value(page, -1) != page) {
            continue;
        }
        starts.append(page);
        pending.append(webtoonRunDirty.value(page, false));
    }

    QElapsedTimer timer;
    timer.start();
    for (const int run : Webtoon::cutOrder(starts, pending, focus)) {
        const int index = starts.indexOf(run);
        if (index < 0 || !pending.at(index)) {
            continue;
        }
        rebuildWebtoonRun(run);
        pending[index] = false;
        if (timer.elapsed() >= budgetMs) {
            break;
        }
    }

    rebuildWebtoonNumbering();

    bool left = false;
    for (int page = 0; page < webtoonShapes.size(); ++page) {
        if (webtoonRunFirst.value(page, -1) == page && webtoonRunDirty.value(page, false)) {
            left = true;
            break;
        }
    }
    webtoonCutPending = left;
    if (!left && isWebtoonComplete() && !webtoonCutDataFresh) {
        webtoonCutDataFresh = true;
        noteWebtoonStateChanged();
        emit webtoonCutDataChanged();
    }
    return left;
}

void Render::rebuildWebtoonSlices()
{
    buildWebtoonRuns();

    if (webtoonAllRunsDirty) {
        // The same as the budgeted path: the tables are replaced run by run, not
        // dropped first (H40).
        webtoonAllRunsDirty = false;
        markWebtoonRunsDirty(true);
    }

    if (webtoonDetected && webtoonSlicingEnabled) {
        for (int page = 0; page < webtoonShapes.size(); ++page) {
            // A page that is no longer the first of a run has no table of its own:
            // it was moved onto the run that took it over. A dirty flag left from
            // before the merge does not make it one again.
            if (webtoonRunFirst.value(page, -1) != page) {
                continue;
            }
            if (webtoonRunDirty.value(page, false)) {
                rebuildWebtoonRun(page);
            }
        }
    }
    rebuildWebtoonNumbering();

    // The rebuild that finishes the last run of a book comes one event-loop turn
    // after the measurement completes, when the state signal has already gone out;
    // this is the table itself saying that the file next to the comic is stale. A
    // table adopted from storage is not news.
    webtoonCutPending = false;
    if (isWebtoonComplete() && !webtoonCutDataFresh) {
        webtoonCutDataFresh = true;
        noteWebtoonStateChanged();
        emit webtoonCutDataChanged();
    }
}

void Render::rebuildWebtoonNumbering()
{
    const int pageCount = webtoonShapes.size();
    if (!webtoonDetected || !webtoonSlicingEnabled || pageCount <= 0) {
        webtoonVirtualPrefix.clear();
        webtoonVirtualTotal = 0;
        return;
    }

    // The numbering follows the tables as they are: a page that is already cut
    // counts its slices, a page that is still waiting counts one. The total grows
    // while the book is measured instead of appearing all at once at the end.
    // The counts are read from the tables, not kept beside them: a count left over
    // from a table that is no longer there is a slice the reader cannot be shown,
    // and the page on screen falls back to the whole file page (H40).
    webtoonVirtualPrefix = QVector<int>(pageCount + 1, 0);
    for (int page = 0; page < pageCount; ++page) {
        int count = 0;
        if (webtoonRunFirst.value(page, -1) == page) {
            const int held = page < webtoonRunSlices.size() ? int(webtoonRunSlices.at(page).size()) : 0;
            count = qMax(1, held);
        }
        webtoonVirtualPrefix[page + 1] = webtoonVirtualPrefix.at(page) + count;
        if (page < webtoonSliceCounts.size()) {
            webtoonSliceCounts[page] = count;
        }
    }
    webtoonVirtualTotal = webtoonVirtualPrefix.last();
}

bool Render::webtoonContentComplete() const
{
    if (webtoonShapes.isEmpty() || webtoonContentMeasured.size() != webtoonShapes.size()) {
        return false;
    }
    for (const bool measured : webtoonContentMeasured) {
        if (!measured) {
            return false;
        }
    }
    return true;
}

int Render::webtoonMeasuredContentPages() const
{
    int measured = 0;
    for (const bool page : webtoonContentMeasured) {
        if (page) {
            ++measured;
        }
    }
    return measured;
}

int Render::webtoonSeamPairsMeasured() const
{
    int measured = 0;
    for (const int seam : webtoonSeams) {
        if (seam >= 0) {
            ++measured;
        }
    }
    return measured;
}

void Render::updateWebtoonCompletion()
{
    const bool complete = !webtoonShapes.isEmpty() && webtoonShapesMeasured >= webtoonShapes.size();
    if (complete == webtoonComplete) {
        return;
    }
    webtoonComplete = complete;
    if (webtoonDetected && webtoonSlicingEnabled) {
        // Every shape is known now, but the tables follow one time slice at a
        // time: a book that finishes its measurement does not stop the thread
        // that draws the page under the reader (H35).
        webtoonCutPending = true;
        scheduleWebtoonRebuild();
        // The pages decoded before the decision are whole pages; the band on
        // screen has to be decoded again.
        invalidate();
        update();
        saveWebtoonState();
    }
    emit webtoonSlicingChanged();
}

Webtoon::State Render::webtoonState() const
{
    Webtoon::State state;
    state.decided = webtoonDetectionDone;
    state.webtoon = webtoonDetected;
    state.complete = webtoonComplete;
    // The retired page-shape setting; the field stays in the stored state so a
    // file written by either build still reads.
    state.aspect = Webtoon::kFallbackAspect;
    state.sizes.reserve(webtoonShapes.size());
    for (const Webtoon::PageShape &shape : webtoonShapes) {
        state.sizes.append(shape.isValid() ? shape.size() : QSize());
    }
    state.joins.reserve(webtoonSeams.size());
    for (const int seam : std::as_const(webtoonSeams)) {
        state.joins.append(qint8(qBound(-1, seam, 2)));
    }
    state.quiet = webtoonQuiet;
    state.ink = webtoonInk;
    state.inkBins = webtoonInkBins;
    state.frameInk = webtoonFrameInk;
    state.borderRows = webtoonBorderRows;
    state.inkScale = webtoonInkScale;
    state.dominant = webtoonDominant;
    state.dominantPair = webtoonDominantPair;
    state.neutral = webtoonNeutral;
    state.balloons = webtoonBalloons;
    state.textLines = webtoonTextLines;
    state.structure = webtoonStructure;
    state.paper = webtoonPaper;
    state.fill = webtoonFill;
    state.tone = webtoonTone;
    state.toneShare = webtoonToneShare;
    state.contentMeasured = webtoonContentMeasured;
    state.rotations = webtoonRotations;
    // The lines live in the user layer now; the forced-split field stays empty so
    // this build writes one record of them, not two.
    state.userMarks = webtoonUserMarks;
    state.manualJoins = webtoonManualJoins;
    state.seamOverrides = webtoonSeamOverrides;
    // No anchors: a page the reader jumped to is not a place where a run starts.
    // The encoding still knows the field, so a measurement written by an older
    // build reads; this one writes none, and the next save of the book drops the
    // ones it carried.
    state.bands = webtoonBands;
    state.background = webtoonBackground;
    state.backgroundCandidates = webtoonBackgroundCandidates;
    state.backgroundAsked = webtoonBackgroundAsked;
    state.analysisVersion = Webtoon::kAnalysisVersion;
    return state;
}

void Render::noteWebtoonStateChanged() const
{
    ++webtoonStateRevisionValue;
    webtoonStateFromStorage = false;
}

void Render::saveWebtoonState() const
{
    if (!webtoonDetectionDone || comicPath.isEmpty()) {
        return;
    }
    noteWebtoonStateChanged();
    const Webtoon::State state = webtoonState();
    // The log takes the pages and seams one record at a time; when it does, the
    // cache does not have to carry the whole page measurement again (I26).
    const bool logged = flushWebtoonMeasurementLog(&state);
    Webtoon::Cache::save(comicPath, state, !logged);
}

void Render::openWebtoonMeasurementLog(const QString &comicPath, int pageCount)
{
    webtoonMeasureLog.reset(new Webtoon::MeasurementLog);
    if (!webtoonMeasureLog->open(comicPath, pageCount)) {
        webtoonMeasureLog.reset();
    }
    webtoonUnloggedPages.clear();
    webtoonUnloggedSeams.clear();
}

bool Render::applyWebtoonMeasurementLog()
{
    if (webtoonMeasureLog == nullptr) {
        return false;
    }
    Webtoon::State state = webtoonState();
    if (webtoonMeasureLog->load(&state) <= 0) {
        return false;
    }
    webtoonSeams = QVector<int>(qMax(0, int(state.joins.size())), -1);
    for (int pair = 0; pair < webtoonSeams.size(); ++pair) {
        webtoonSeams[pair] = qBound(-1, int(state.joins.at(pair)), 2);
    }
    webtoonContentMeasured = state.contentMeasured;
    webtoonBands = state.bands;
    webtoonQuiet = state.quiet;
    webtoonInk = state.ink;
    webtoonInkBins = state.inkBins;
    webtoonFrameInk = state.frameInk;
    webtoonBorderRows = state.borderRows;
    webtoonInkScale = state.inkScale;
    webtoonDominant = state.dominant;
    webtoonDominantPair = state.dominantPair;
    webtoonNeutral = state.neutral;
    webtoonBalloons = state.balloons;
    webtoonTextLines = state.textLines;
    webtoonStructure = state.structure;
    webtoonPaper = state.paper;
    webtoonFill = state.fill;
    webtoonTone = state.tone;
    webtoonToneShare = state.toneShare;
    noteWebtoonStateChanged();
    return true;
}

bool Render::flushWebtoonMeasurementLog(const Webtoon::State *state) const
{
    if (webtoonMeasureLog == nullptr || comicPath.isEmpty()) {
        return false;
    }
    if (webtoonUnloggedPages.isEmpty() && webtoonUnloggedSeams.isEmpty()) {
        // Nothing new this time: the log still holds what the cache may skip.
        return webtoonMeasureLog->holdsMeasurement();
    }
    const Webtoon::State built = state != nullptr ? *state : webtoonState();
    if (!webtoonMeasureLog->append(built, webtoonUnloggedPages, webtoonUnloggedSeams)) {
        // The cache keeps the pages until the log can take them, so a read-only
        // cache directory costs a big file, not the measurement.
        return false;
    }
    webtoonUnloggedPages.clear();
    webtoonUnloggedSeams.clear();
    return true;
}

void Render::refreshWebtoonSlicing()
{
    if (!hasLoadedComic()) {
        return;
    }

    // A re-measure of the same book keeps the reader's marks: their rows name a
    // drawing that did not move. The analysis forgets them for a moment, so they
    // are put back before the pages are cut again.
    const Webtoon::UserMarks keptMarks = webtoonUserMarks;
    const QVector<Webtoon::TransformMark> keptRotations = webtoonRotations;
    const QVector<QPoint> keptJoins = webtoonManualJoins;
    const QVector<qint8> keptSeams = webtoonSeamOverrides;
    const bool keptDirty = webtoonMarksDirty;

    Webtoon::Cache::remove(comicPath);
    hasPendingWebtoonState = false;
    startWebtoonAnalysis();

    webtoonUserMarks = keptMarks;
    webtoonRotations = keptRotations;
    webtoonManualJoins = keptJoins;
    webtoonSeamOverrides = keptSeams;
    webtoonMarksDirty = keptDirty;
    if (webtoonSlicingEnabled) {
        rebuildWebtoonSlices();
    }
    invalidate();
    update();
    saveWebtoonUserMarks();
    emit webtoonSlicingChanged();
}

void Render::clearWebtoonCache()
{
    Webtoon::Cache::clear();
}

void Render::save()
{
    // spread-join: a closed reader keeps the prefix the scan reached, not only
    // the complete table written when the last page arrived.
    saveSpreadScanState(true);
    comic->saveBookmarks();
}

Bookmarks *Render::getBookmarks()
{
    return comic->bm;
}

void Render::reload()
{
    if (comic) {
        invalidate();
        update();
    }
}

void Render::updateFilters(int brightness, int contrast, int gamma)
{
    for (int i = 0; i < filters.count(); i++) {
        auto *filter = filters.at(i);
        if (typeid(*filter) == typeid(BrightnessFilter))
            filter->setLevel(brightness);
        if (typeid(*filter) == typeid(ContrastFilter))
            filter->setLevel(contrast);
        if (typeid(*filter) == typeid(GammaFilter))
            filter->setLevel(gamma);
    }

    reload();
}

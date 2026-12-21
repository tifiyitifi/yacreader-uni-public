#include "dupl_analyzer.h"

#include <QMetaObject>
#include <QPointer>
#include <QRunnable>
#include <QThreadPool>

#include <algorithm>
#include <utility>

namespace YACReader {
namespace Compare {
namespace Dupl {

namespace {

void decodeSource(PageSource &source, QVector<Feature> &features, const Settings &settings,
                  AnalysisResult &result, int &decoded,
                  const std::function<bool(int decoded, int totalPages)> &progress,
                  const std::atomic_bool *cancelled, bool &stopped)
{
    for (int page = 0; page < features.size(); ++page) {
        if (cancelled != nullptr && cancelled->load()) {
            stopped = true;
            return;
        }

        const QImage image = source.pageImage(page);
        if (image.isNull() || !sizeAccepted(image.size(), settings)) {
            ++result.skippedPages;
        } else {
            Feature feature = buildFeature(image, settings);
            if (feature.valid) {
                features[page] = std::move(feature);
            } else {
                ++result.skippedPages;
            }
        }

        ++decoded;
        if (progress != nullptr && !progress(decoded, result.totalPages)) {
            stopped = true;
            return;
        }
    }
}

}

AnalysisResult analyze(PageSource &left, PageSource &right, const Settings &settings,
                       const std::function<bool(int decoded, int totalPages)> &progress,
                       const std::atomic_bool *cancelled)
{
    AnalysisResult result;
    result.settings = settings;
    result.leftPages = std::max(0, left.pageCount());
    result.rightPages = std::max(0, right.pageCount());
    result.totalPages = result.leftPages + result.rightPages;

    QVector<Feature> leftFeatures(result.leftPages);
    QVector<Feature> rightFeatures(result.rightPages);

    bool stopped = false;
    int decoded = 0;
    decodeSource(left, leftFeatures, settings, result, decoded, progress, cancelled, stopped);
    if (!stopped) {
        decodeSource(right, rightFeatures, settings, result, decoded, progress, cancelled, stopped);
    }

    result.decodedPages = decoded;
    result.cancelled = stopped;
    if (stopped) {
        // A cancelled run produces no pairs: a partial list would look like a result that
        // found only a few pages, and the caller asked it to stop.
        return result;
    }

    result.set = matchBooks(leftFeatures, rightFeatures, settings);
    return result;
}

class Analyzer::Task : public QRunnable
{
public:
    Task(Analyzer *owner, quint64 runId, std::shared_ptr<std::atomic_bool> cancellation,
         std::unique_ptr<PageSource> left, std::unique_ptr<PageSource> right,
         const Settings &settings, const QString &leftPath, const QString &rightPath)
        : owner(owner), runId(runId), cancellation(std::move(cancellation)), left(std::move(left)), right(std::move(right)), settings(settings), leftPath(leftPath), rightPath(rightPath)
    {
    }

    void run() override
    {
        auto report = [this](int decoded, int totalPages) {
            if (cancellation->load()) {
                return false;
            }
            Analyzer *analyzer = owner.data();
            if (analyzer == nullptr) {
                return false;
            }
            QMetaObject::invokeMethod(analyzer, [analyzer, decoded, totalPages] { emit analyzer->progressed(decoded, totalPages); }, Qt::QueuedConnection);
            return true;
        };

        AnalysisResult result = analyze(*left, *right, settings, report, cancellation.get());
        result.leftPath = leftPath;
        result.rightPath = rightPath;

        Analyzer *analyzer = owner.data();
        if (analyzer != nullptr) {
            QMetaObject::invokeMethod(analyzer, [analyzer, runId = runId, result = std::move(result)]() mutable { analyzer->deliver(runId, std::move(result)); }, Qt::QueuedConnection);
        }
    }

private:
    QPointer<Analyzer> owner;
    quint64 runId;
    std::shared_ptr<std::atomic_bool> cancellation;
    std::unique_ptr<PageSource> left;
    std::unique_ptr<PageSource> right;
    Settings settings;
    QString leftPath;
    QString rightPath;
};

Analyzer::Analyzer(QObject *parent)
    : QObject(parent)
{
}

Analyzer::~Analyzer()
{
    // The task keeps its own sources and cancellation flag and drops its result when the
    // window is gone; nothing here waits for a decode that could take a while.
    cancel();
}

void Analyzer::start(std::unique_ptr<PageSource> left, std::unique_ptr<PageSource> right, const Settings &settings,
                     const QString &leftPath, const QString &rightPath)
{
    cancel();
    cancellation = std::make_shared<std::atomic_bool>(false);
    ++currentRunId;
    running = true;
    QThreadPool::globalInstance()->start(
            new Task(this, currentRunId, cancellation, std::move(left), std::move(right), settings, leftPath, rightPath));
}

void Analyzer::cancel()
{
    if (cancellation != nullptr) {
        cancellation->store(true);
    }
    // Invalidate any result the task has already queued: the caller has cleared the session
    // the run was about, and delivering it would write those pairs into the next pair of books.
    ++currentRunId;
    cancellation.reset();
    running = false;
}

bool Analyzer::isRunning() const
{
    return running;
}

void Analyzer::deliver(quint64 runId, AnalysisResult result)
{
    // A run that was replaced by a newer start() delivers too; only the newest one is the
    // one the window is waiting for.
    if (runId != currentRunId) {
        return;
    }

    lastResult = std::move(result);
    running = false;
    cancellation.reset();
    emit finished();
}

}
}
}

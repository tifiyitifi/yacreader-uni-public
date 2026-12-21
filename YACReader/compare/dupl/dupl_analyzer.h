#ifndef YACREADER_COMPARE_DUPL_ANALYZER_H
#define YACREADER_COMPARE_DUPL_ANALYZER_H

#include "dupl_feature.h"
#include "dupl_matcher.h"
#include "dupl_settings.h"

#include <QObject>
#include <QString>

#include <atomic>
#include <functional>
#include <memory>

namespace YACReader {
namespace Compare {
namespace Dupl {

// The decoded pages of one comic, in raw file page order. A run owns its sources and calls
// them from one worker thread, so an implementation does not have to be shared between
// runs. A null image means the page cannot be read at the moment (a PDF page that has not
// been rendered yet, a damaged entry, a page that is not ready); the run skips it and counts
// it instead of guessing.
class PageSource
{
public:
    virtual ~PageSource() = default;
    virtual int pageCount() const = 0;
    virtual QImage pageImage(int page) = 0;
};

struct AnalysisResult {
    // Empty when the run was cancelled or when either book could not be read.
    MatchSet set;
    Settings settings;
    // The two books the run was made for, so a late result cannot be taken for
    // the pair the window shows now.
    QString leftPath;
    QString rightPath;
    int leftPages = 0;
    int rightPages = 0;
    int totalPages = 0;
    int decodedPages = 0;
    // Pages that could not be read, were too small or too large for the settings, or could
    // not be turned into a feature.
    int skippedPages = 0;
    bool cancelled = false;
};

// The whole run, synchronously: build a feature per page of both books, compare every page
// of one with every page of the other and apply the greedy lock. `progress` is called with
// (decoded, total) after each page and returns false to stop; `cancelled` is polled at the
// same points.
AnalysisResult analyze(PageSource &left, PageSource &right, const Settings &settings,
                       const std::function<bool(int decoded, int totalPages)> &progress = { },
                       const std::atomic_bool *cancelled = nullptr);

// Runs analyze() off the caller's thread and reports from the caller's thread. A run that
// was cancelled or replaced delivers nothing: the window has already forgotten the books it
// was about, and a late delivery would be applied to the pair on screen now.
class Analyzer : public QObject
{
    Q_OBJECT
public:
    explicit Analyzer(QObject *parent = nullptr);
    ~Analyzer() override;

    void start(std::unique_ptr<PageSource> left, std::unique_ptr<PageSource> right, const Settings &settings,
               const QString &leftPath = QString(), const QString &rightPath = QString());
    void cancel();
    bool isRunning() const;

    // The result of the last run that finished. Its `set` is empty until then.
    const AnalysisResult &result() const { return lastResult; }

signals:
    void progressed(int decoded, int totalPages);
    void finished();

private:
    class Task;

    void deliver(quint64 runId, AnalysisResult result);

    // Shared with the task that may outlive this object: cancel() can set it after the
    // analyzer is gone, and the task checks it while decoding.
    std::shared_ptr<std::atomic_bool> cancellation;
    quint64 currentRunId = 0;
    AnalysisResult lastResult;
    bool running = false;
};

}
}
}

#endif // YACREADER_COMPARE_DUPL_ANALYZER_H

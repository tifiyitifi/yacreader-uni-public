#ifndef YACREADER_PAGE_EDIT_PAIR_VERIFIER_H
#define YACREADER_PAGE_EDIT_PAIR_VERIFIER_H

#include <QString>
#include <QVector>

#include <atomic>
#include <functional>

namespace YACReader {
namespace PageEdit {

// One pair of pages to check, identified by the step it belongs to, so the
// window can jump to the first difference by step and not by page.
struct PairVerifyEntry {
    int step = 0;
    int left = -1;
    int right = -1;
};

struct PairVerifyResult {
    int identical = 0;
    int different = 0;
    int firstDifferentStep = -1;
    bool cancelled = false;
    QString error;
};

// Reads the pages named by `pairs` from both archives and compares their bytes,
// the same test the window runs on the page on screen. Blocking, so it can run
// on a worker and so a test can call it directly; only one pair is held in
// memory at a time. `progress` receives (done, total) at the start, while the
// walk runs and at the end.
PairVerifyResult verifyPairContent(const QString &leftPath,
                                   const QString &rightPath,
                                   const QVector<PairVerifyEntry> &pairs,
                                   const std::atomic_bool *cancelled = nullptr,
                                   const std::function<void(int, int)> &progress = { });

} // namespace PageEdit
} // namespace YACReader

#endif // YACREADER_PAGE_EDIT_PAIR_VERIFIER_H

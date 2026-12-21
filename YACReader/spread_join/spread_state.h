#ifndef SPREAD_STATE_H
#define SPREAD_STATE_H

#include "spread_detector.h"

#include <QByteArray>
#include <QString>
#include <QVector>

// spread-join: what one scan of a book measured, so a page manga is not decoded
// from the first page again every time it is opened.
//
// The state is the automatic half only: the reader's manual verdicts live in
// `spread_override_store` and always win. A stored state is used only when the
// page count, the detector version and the two settings it was measured with
// still match; a changed book or a changed rule measures it again.
namespace SpreadJoin {

// The layout of the blob this state is written as. Bumped when a field moves.
constexpr int kSpreadScanFormatVersion = 1;
// The version of the detector and its thresholds. Bumped when a change makes a
// stored verdict wrong; every book is measured again.
constexpr int kSpreadAnalysisVersion = 1;

// Where the state of a comic belongs. A comic of a library is stored in that
// library's database, keyed by its comic_info row. `comicInfoId` is zero for a
// comic opened on its own, and the state then lives in the reader's cache
// folder. Same shape as the page-ops and page-edit keys.
struct SpreadStoreKey {
    QString comicPath;
    QString libraryRoot;
    qint64 comicInfoId = 0;

    bool usesDatabase() const { return !libraryRoot.isEmpty() && comicInfoId > 0; }
};

struct ScanState {
    int pageCount = 0;
    // The last page the scan measured, -1 before the first result. The pages
    // after it are unknown and the next scan resumes there.
    int scannedThrough = -1;
    // True when the first pages could not be half of a spread and the scan gave
    // up; the grouping uses the prefix it did measure.
    bool aborted = false;
    int sensitivity = 1;
    int maxOverlap = 12;
    int detectorVersion = 0;

    QVector<PageShape> shapes;
    QVector<PairState> pairs;
    QVector<SpreadAnalysis> analyses;

    bool isEmpty() const { return shapes.isEmpty() || pageCount <= 0; }

    // Whether the state describes this book under the current rules. The
    // detector version and both settings are part of the answer: a stored
    // verdict measured with other thresholds is not reusable.
    bool isValidFor(int pageCount, int sensitivity, int maxOverlap) const;
};

QByteArray encodeScanState(const ScanState &state);
bool decodeScanState(const QByteArray &data, ScanState *state);

// The identity of a comic file, as the tightest thing a cache can key on: the
// absolute path, its size and its modification time. A folder comic has no size
// of its own, so its file count stands in for it.
QString comicIdentity(const QString &comicPath);
QString storageKey(const QString &comicPath, int formatVersion);

} // namespace SpreadJoin

#endif // SPREAD_STATE_H

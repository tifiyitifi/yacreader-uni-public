#ifndef WEBTOON_MEASUREMENT_LOG_H
#define WEBTOON_MEASUREMENT_LOG_H

#include "webtoon_state.h"

#include <QSet>
#include <QString>

class QFile;

namespace Webtoon {

// The measurement of a book, appended one record at a time instead of rewritten
// as one blob. A sweep measures 1825 pages and 1824 seams; the cache that holds
// them is one file of tens of megabytes, so every save rewrites all of it, and
// the cache keeps only the last 64 books. This log is the same measurement in
// small records: a page or a seam is one append, a session that stops leaves the
// finished pages on disk, and the cache's book limit no longer throws the work
// away with the book.
//
// Records are independent. A later record for the same page wins, so a page
// measured twice costs a second record rather than a rewrite, and a file whose
// last record was cut short by a crash still reads up to the last whole one. The
// header names the analysis and slicing versions and the page count: a log that
// does not match the open book is not read at all.
class MeasurementLog
{
public:
    // Where the log of a book lives: beside the measurement cache, under the
    // same key, with a `.measure` suffix. It outlives the cache's `.bin`.
    static QString pathFor(const QString &comicPath);
    // Drops the log of one book, for "measure this comic again".
    static void remove(const QString &comicPath);
    // Drops every log of this feature.
    static void clear();

    // Prepares the log of one open book. Does not create or truncate anything:
    // the file appears with the first record.
    bool open(const QString &comicPath, int pageCount);

    // Applies every whole record to `state` (page content and seam answers).
    // The per-page vectors are sized to the page count first, so a state that
    // carries no measurement yet is ready for the log's. Returns the number of
    // records applied, pages and seams together.
    int load(State *state) const;

    // Appends one record per page in `pages` and per pair in `pairs`. One open,
    // one flush; nothing is written when both sets are empty.
    bool append(const State &state, const QSet<int> &pages, const QSet<int> &pairs);

    // True when the file exists and its header names this book and these
    // versions: the reader will find the pages there.
    bool holdsMeasurement() const;

    bool isOpen() const { return !path.isEmpty(); }

private:
    bool headerIsCurrent() const;
    bool writeHeader(QFile *file) const;
    void trim() const;

    QString path;
    int pages = 0;
};

} // namespace Webtoon

#endif // WEBTOON_MEASUREMENT_LOG_H

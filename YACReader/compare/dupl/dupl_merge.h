#ifndef YACREADER_COMPARE_DUPL_MERGE_H
#define YACREADER_COMPARE_DUPL_MERGE_H

#include "dupl_export_settings.h"
#include "dupl_session.h"

#include <QByteArray>
#include <QString>
#include <QVector>

namespace YACReader {
namespace Compare {
namespace Dupl {

// The pages the merged comic will have, in book pages and in reading order.
//
// The books are scanned as they are read, the left one first, then the right one. The first
// page of a group that the scan reaches places the whole group; a page already placed by an
// earlier group is not placed again. A page that belongs to no group stays where the scan
// found it. Pages marked for deletion are dropped wherever they are.
//
// Inside a group the pages are ordered around the pair the greedy pass locked: earlier pages
// first, later ones after, so the two versions of a page stay together. Two pages at the same
// distance from the anchor keep the left-to-right order of the panes, which is what makes a
// swapped comparison produce the other order; the rest of a book keeps its page order.
//
// `leftBook` is the book in the left pane. The groups are the ones the table shows, with the
// pairs the user called not a duplicate cut out, so a verdict really does separate two pages in
// the output instead of only greying a row.
QVector<PageRef> mergedPageOrder(const Session &session, Book leftBook);

// The pages of one book in reading order that an export keeps: every page not marked for
// deletion, or only the pages marked to keep.
QVector<PageRef> selectedBookPages(const Session &session, Book book, ExportContent content);

// The merged order for an export. The explicit order edited in the preview is filtered by the
// marks and the content rule; with no explicit order yet, the default interleave by page number
// is used. The duplicate analysis plays no part in it.
QVector<PageRef> exportedMergedPageOrder(const Session &session, Book leftBook, ExportContent content);

// The default order of a merged comic: the pages of the two books interleaved by page number,
// the left book first when both have that page. The analysis plays no part in it.
QVector<PageRef> defaultMergedPageOrder(const Session &session, Book leftBook);

// Keep `session`'s explicit order if it still covers both books exactly once; otherwise build
// the default for the current left book. Returns the order that will be exported.
QVector<PageRef> ensuredMergedPageOrder(Session &session, Book leftBook);

// The path of the new comic: next to A, named after both books, with the extension the reader
// uses for its archives. An existing file is never overwritten: the first free " (N)" is used.
QString mergedFilePath(const QString &pathA, const QString &pathB);

// The same name, in the folder the user chose instead of A's. The two books can live in
// different folders, even in different libraries, so the merge has to be able to write into
// either; the name still comes from both of them and a file is still never replaced.
QString mergedFilePathIn(const QString &directory, const QString &pathA, const QString &pathB);

// The extension of a page, sniffed from its bytes. A comic stores the pages with names that
// `Comic` does not expose, and a PDF page is rendered to an image that has no name at all, so
// the type of the data is the only thing that can be trusted. Unknown data is written as
// ".jpg", which every reader accepts even when it is wrong.
QString suffixOf(const QByteArray &bytes);

}
}
}

#endif // YACREADER_COMPARE_DUPL_MERGE_H

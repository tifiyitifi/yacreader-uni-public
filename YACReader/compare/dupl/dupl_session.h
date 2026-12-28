#ifndef YACREADER_COMPARE_DUPL_SESSION_H
#define YACREADER_COMPARE_DUPL_SESSION_H

#include "dupl_matcher.h"
#include "dupl_settings.h"

#include <QHash>
#include <QMetaType>
#include <QSet>
#include <QString>
#include <QStringList>
#include <QVector>

namespace YACReader {
namespace Compare {
namespace Dupl {

// The two comics of a comparison. Everything the duplicate detection remembers is keyed by
// the book, never by the pane: swapping the panes moves the books, not the pairs, the marks or
// the group the user is reading.
enum class Book {
    A = 0,
    B = 1
};

struct PageRef {
    Book book = Book::A;
    int page = 0;
};

inline bool operator==(const PageRef &first, const PageRef &second)
{
    return first.book == second.book && first.page == second.page;
}

inline size_t qHash(const PageRef &ref, size_t seed = 0)
{
    return ::qHash(int(ref.book) * 1000003 + ref.page, seed);
}

// One accepted pair, in book pages. `locked` is the greedy lock of the run (the pair that owns
// both pages in the "one page each" view); `group` is 0 when the pair is not part of any group
// and the number of its group (from 1) otherwise. Group 0 is the user's own page, which is not
// a group of pages but the position the reader is at.
struct MatchRow {
    int pageA = -1;
    int pageB = -1;
    double difference = 0.0;
    bool locked = true;
    int group = 0;
};

// Everything the duplicate detection knows about one pair of books: the pairs of the last run,
// the groups they form, the pages the user marked, and the page the user is at.
//
// The pairs are found in book order (every page of A against every page of B) and stay in that
// order for the life of the session, so a swap only changes which side shows which book.
class Session
{
public:
    // Both books, by absolute path and page count. The paths are how a stored session is found
    // again; the counts are what makes a page number meaningful without opening the comic.
    void setBooks(const QString &pathA, int pagesA, const QString &pathB, int pagesB);
    bool hasBooks() const { return !bookPaths[0].isEmpty() && !bookPaths[1].isEmpty(); }
    void clearBooks();
    const QString &bookPath(Book book) const { return bookPaths[int(book)]; }
    int pageCount(Book book) const { return bookPages[int(book)]; }
    void setPageCount(Book book, int pages) { bookPages[int(book)] = pages; }
    // The book a path names. Both books are never the same file: that comparison is refused.
    Book bookOfPath(const QString &absolutePath) const;
    bool namesBook(const QString &absolutePath) const;
    bool namesBothBooks(const QString &first, const QString &second) const;

    // The pairs of a run, with the settings it was made with. The groups are worked out from
    // the pairs: two pages are in one group when a chain of accepted pairs joins them. They are
    // not the rows of the results table (one pair, one row): they are the pages the merge writes
    // next to each other and the set Preselect keeps one page of.
    void setRows(const QVector<Match> &matches, const Settings &settings, int skippedPages);
    void clearRows();
    bool hasRows() const { return !rowList.isEmpty(); }
    // A run has been made for these books, even when it found nothing: the strip says "0
    // pairs" for this and "not analysed" for the other.
    bool isAnalysed() const { return analysed; }
    // Bumped whenever the pair list changes, so a view can tell whether it has to rebuild.
    int rowsRevision() const { return revision; }
    const QVector<MatchRow> &rows() const { return rowList; }
    // groups[i] is group i + 1, its pages ordered the way a merged comic would show them: the
    // pages of A first, ascending, then the pages of B.
    const QVector<QVector<PageRef>> &groups() const { return groupList; }
    int groupCount() const { return int(groupList.size()); }
    // The groups again, optionally leaving out the pairs the user called not a duplicate. The
    // table keeps the groups every pair forms, so marking a pair does not renumber its rows;
    // the merged comic uses the same groups with those pairs cut, so a page the user said is
    // not a duplicate is never moved next to the page it was paired with.
    QVector<QVector<PageRef>> groupPages(bool ignoreMistakes) const;
    // The pair, in either order, or null when the two pages are not an accepted pair.
    const MatchRow *findPair(int pageA, int pageB) const;
    bool isPair(int pageA, int pageB) const { return findPair(pageA, pageB) != nullptr; }

    const Settings &settings() const { return runSettings; }
    int skippedPages() const { return skipped; }
    // The settings the pairs were found with no longer describe the detection.
    void setStale(bool stale);
    bool isStale() const { return stale; }

    // The files the two books were last exported to. The first one is kept under the old
    // single-file accessors so an older session file and its tests keep reading the merged file.
    // The export is not a result of the detection: it survives a load like the marks do, and it
    // is forgotten with the pair.
    const QString &mergedFile() const { return mergedPath; }
    void setMergedFile(const QString &path);
    const QStringList &exportedFiles() const { return exportedPaths; }
    void setExportedFiles(const QStringList &paths);

    // The explicit order of every page of both books for a merged export. It belongs to the
    // running comparison only: the session store does not write it, and the runtime export
    // store keeps it until the application exits. The marks and this order are independent of
    // the analysis; the preview is the only thing that decides how a merged archive is built.
    const QVector<PageRef> &exportOrder() const { return orderedPages; }
    void setExportOrder(const QVector<PageRef> &pages);
    bool hasExportOrder() const;
    void resetExportOrder(Book leftBook);
    void ensureExportOrder(Book leftBook);

    // The pages marked for deletion, by book. A mark survives a new run: it is about the page,
    // not about the pair that happened to point at it.
    void setDeleted(const PageRef &page, bool deleted);
    bool isDeleted(const PageRef &page) const { return deletedPages.contains(page); }
    const QSet<PageRef> &deleted() const { return deletedPages; }
    void setDeletedPages(const QSet<PageRef> &pages);
    int deletedCount() const { return int(deletedPages.size()); }

    // The pages marked to keep for export. A page is either deleted, saved or has no mark: the
    // two sets never contain the same page. A saved page is exported by "saved only" and by
    // "not deleted"; an unmarked page only by "not deleted".
    void setSaved(const PageRef &page, bool saved);
    bool isSaved(const PageRef &page) const { return savedPages.contains(page); }
    const QSet<PageRef> &saved() const { return savedPages; }
    void setSavedPages(const QSet<PageRef> &pages);
    int savedCount() const { return int(savedPages.size()); }
    bool hasMarks() const { return !deletedPages.isEmpty() || !savedPages.isEmpty(); }
    void setMark(const PageRef &page, bool deleted, bool saved);

    // A pair that is not a duplicate after all: it is left out of the counts and of the merged
    // comic, without touching the pages themselves.
    void setMistake(int pageA, int pageB, bool mistake);
    bool isMistake(int pageA, int pageB) const;
    const QSet<QPair<int, int>> &mistakes() const { return mistakeRows; }
    void setMistakes(const QSet<QPair<int, int>> &pairs) { mistakeRows = pairs; }

    // The page of each book the user is reading. `browsing` is true while the panes were moved
    // to a pair by the results list instead of by the user, and the own pages stay where they
    // were until the user turns a page again. The results table shows the groups from 1; the
    // own page is the button above it, not a row.
    void setOwnPage(Book book, int page) { ownPages[int(book)] = page; }
    int ownPage(Book book) const { return ownPages[int(book)]; }
    void setBrowsing(bool browsing) { this->browsing = browsing; }
    bool isBrowsing() const { return browsing; }

    void setSelectedRow(int row) { selectedRow = row; }
    int selected() const { return selectedRow; }

private:
    void rebuildGroups();

    QString bookPaths[2];
    int bookPages[2] = { 0, 0 };
    QVector<MatchRow> rowList;
    QVector<QVector<PageRef>> groupList;
    Settings runSettings;
    int skipped = 0;
    bool stale = false;
    bool analysed = false;
    int revision = 0;
    QSet<PageRef> deletedPages;
    QSet<PageRef> savedPages;
    QSet<QPair<int, int>> mistakeRows;
    int ownPages[2] = { 0, 0 };
    bool browsing = false;
    int selectedRow = -1;
    QString mergedPath;
    QStringList exportedPaths;
    QVector<PageRef> orderedPages;
};

}
}
}

#endif // YACREADER_COMPARE_DUPL_SESSION_H

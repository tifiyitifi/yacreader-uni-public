#include "dupl_session.h"

#include <QFileInfo>

#include <algorithm>

namespace YACReader {
namespace Compare {
namespace Dupl {

namespace {

// The same rule the comparison uses to refuse a comic against itself: a case-insensitive
// comparison of the resolved path on Windows, the resolved path elsewhere.
bool namesTheSameFile(const QString &first, const QString &second)
{
    if (first.isEmpty() || second.isEmpty())
        return false;

    const auto canonicalPath = [](const QString &path) {
        const QFileInfo info(path);
        const QString resolved = info.canonicalFilePath();
        return resolved.isEmpty() ? info.absoluteFilePath() : resolved;
    };

#ifdef Q_OS_WIN
    return QString::compare(canonicalPath(first), canonicalPath(second), Qt::CaseInsensitive) == 0;
#else
    return canonicalPath(first) == canonicalPath(second);
#endif
}

// A page of one of the books, so the union-find below can join the two ends of a pair.
struct Node {
    Book book;
    int page;
};

}

void Session::setBooks(const QString &pathA, int pagesA, const QString &pathB, int pagesB)
{
    const bool sameBooks = hasBooks() && namesTheSameFile(pathA, bookPaths[0]) && namesTheSameFile(pathB, bookPaths[1]) && pagesA == bookPages[0] && pagesB == bookPages[1];
    bookPaths[0] = pathA;
    bookPaths[1] = pathB;
    bookPages[0] = pagesA;
    bookPages[1] = pagesB;
    if (!sameBooks)
        orderedPages.clear();
    // Another pair of books: whatever view of the session there is has to be rebuilt, even
    // before a run (group 0 exists from the start).
    ++revision;
}

void Session::clearBooks()
{
    bookPaths[0].clear();
    bookPaths[1].clear();
    bookPages[0] = 0;
    bookPages[1] = 0;
    clearRows();
    deletedPages.clear();
    savedPages.clear();
    mistakeRows.clear();
    ownPages[0] = 0;
    ownPages[1] = 0;
    browsing = false;
    selectedRow = -1;
    mergedPath.clear();
    exportedPaths.clear();
    orderedPages.clear();
    ++revision;
}

Book Session::bookOfPath(const QString &absolutePath) const
{
    // B first: with the two paths never naming the same file, the order only matters for a
    // path that names neither, which returns A like an empty session does.
    if (namesTheSameFile(absolutePath, bookPaths[1]))
        return Book::B;
    return Book::A;
}

bool Session::namesBook(const QString &absolutePath) const
{
    return namesTheSameFile(absolutePath, bookPaths[0]) || namesTheSameFile(absolutePath, bookPaths[1]);
}

bool Session::namesBothBooks(const QString &first, const QString &second) const
{
    if (!hasBooks())
        return false;

    const bool straight = namesTheSameFile(first, bookPaths[0]) && namesTheSameFile(second, bookPaths[1]);
    const bool swapped = namesTheSameFile(first, bookPaths[1]) && namesTheSameFile(second, bookPaths[0]);
    return straight || swapped;
}

void Session::setRows(const QVector<Match> &matches, const Settings &settings, int skippedPages)
{
    runSettings = settings;
    skipped = skippedPages;
    stale = false;
    analysed = true;
    ++revision;
    rowList.clear();
    rowList.reserve(matches.size());
    for (const Match &match : matches) {
        MatchRow row;
        row.pageA = match.leftPage;
        row.pageB = match.rightPage;
        row.difference = match.difference;
        row.locked = match.locked;
        rowList.append(row);
    }

    rebuildGroups();
}

void Session::clearRows()
{
    rowList.clear();
    groupList.clear();
    skipped = 0;
    stale = false;
    analysed = false;
    selectedRow = -1;
    ++revision;
}

void Session::setStale(bool stale)
{
    this->stale = stale;
}

void Session::rebuildGroups()
{
    groupList = groupPages(false);

    // The group of a pair is the group of its pages. A page belongs to one group only, so the
    // first pair that names it decides for all of them.
    QHash<PageRef, int> groupOfPage;
    for (int index = 0; index < groupList.size(); ++index) {
        for (const PageRef &page : groupList.at(index))
            groupOfPage.insert(page, index + 1);
    }
    for (MatchRow &row : rowList) {
        const auto found = groupOfPage.constFind({ Book::A, row.pageA });
        row.group = found == groupOfPage.constEnd() ? 0 : *found;
    }
}

QVector<QVector<PageRef>> Session::groupPages(bool ignoreMistakes) const
{
    QVector<QVector<PageRef>> groups;

    // Union-find over the pages: A5—B3 and B3—A7 are one group of three pages, because a page
    // can be the match of several pages of the other book. The two books are numbered apart,
    // so a page of A never shares a node with a page of B of the same number.
    QHash<PageRef, int> nodeOf;
    QVector<PageRef> nodes;
    QVector<int> parent;
    const auto nodeFor = [&](Book book, int page) {
        const PageRef ref { book, page };
        const auto found = nodeOf.constFind(ref);
        if (found != nodeOf.constEnd())
            return *found;

        const int index = int(nodes.size());
        nodeOf.insert(ref, index);
        nodes.append(ref);
        parent.append(index);
        return index;
    };

    // A pair joins its two pages unless the user said it is not a duplicate and the caller
    // wants those verdicts to cut the group.
    const auto joins = [this, ignoreMistakes](const MatchRow &row) {
        if (row.pageA < 0 || row.pageB < 0)
            return false;
        return !ignoreMistakes || !isMistake(row.pageA, row.pageB);
    };

    for (const MatchRow &row : rowList) {
        if (!joins(row))
            continue;
        nodeFor(Book::A, row.pageA);
        nodeFor(Book::B, row.pageB);
    }

    const auto rootOf = [&](int node) {
        int root = node;
        while (parent[root] != root)
            root = parent[root];
        // Path compression, so a long chain of pairs stays cheap to walk.
        while (parent[node] != root) {
            const int next = parent[node];
            parent[node] = root;
            node = next;
        }
        return root;
    };

    for (const MatchRow &row : rowList) {
        if (!joins(row))
            continue;
        const int first = rootOf(nodeOf.value({ Book::A, row.pageA }));
        const int second = rootOf(nodeOf.value({ Book::B, row.pageB }));
        if (first != second)
            parent[second] = first;
    }

    // One bucket per root, in the order of the first page of each group: the groups are
    // numbered the way the pages are read, A first.
    QHash<int, QVector<PageRef>> buckets;
    QVector<int> roots;
    for (int node = 0; node < nodes.size(); ++node) {
        const int root = rootOf(node);
        if (!buckets.contains(root))
            roots.append(root);
        buckets[root].append(nodes.at(node));
    }

    std::sort(roots.begin(), roots.end(), [&nodes](int first, int second) {
        const PageRef &left = nodes.at(first);
        const PageRef &right = nodes.at(second);
        if (left.book != right.book)
            return left.book == Book::A;
        return left.page < right.page;
    });

    for (int root : roots) {
        QVector<PageRef> pages = buckets.value(root);
        std::sort(pages.begin(), pages.end(), [](const PageRef &left, const PageRef &right) {
            if (left.book != right.book)
                return left.book == Book::A;
            return left.page < right.page;
        });
        groups.append(pages);
    }

    return groups;
}

const MatchRow *Session::findPair(int pageA, int pageB) const
{
    for (const MatchRow &row : rowList) {
        if (row.pageA == pageA && row.pageB == pageB)
            return &row;
    }
    return nullptr;
}

void Session::setMergedFile(const QString &path)
{
    mergedPath = path;
    exportedPaths = path.isEmpty() ? QStringList() : QStringList { path };
}

void Session::setExportedFiles(const QStringList &paths)
{
    exportedPaths = paths;
    mergedPath = paths.isEmpty() ? QString() : paths.first();
}

bool Session::hasExportOrder() const
{
    if (!hasBooks() || orderedPages.isEmpty())
        return false;
    QSet<PageRef> seen;
    for (const PageRef &page : orderedPages) {
        if (page.page < 0 || page.page >= pageCount(page.book) || seen.contains(page))
            return false;
        seen.insert(page);
    }
    return seen.size() == pageCount(Book::A) + pageCount(Book::B);
}

void Session::setExportOrder(const QVector<PageRef> &pages)
{
    orderedPages = pages;
    if (!hasExportOrder())
        orderedPages.clear();
    ++revision;
}

void Session::resetExportOrder(Book leftBook)
{
    const Book rightBook = leftBook == Book::A ? Book::B : Book::A;
    const int leftPages = pageCount(leftBook);
    const int rightPages = pageCount(rightBook);
    const int count = std::max(leftPages, rightPages);
    orderedPages.clear();
    orderedPages.reserve(leftPages + rightPages);
    for (int page = 0; page < count; ++page) {
        if (page < leftPages)
            orderedPages.append({ leftBook, page });
        if (page < rightPages)
            orderedPages.append({ rightBook, page });
    }
    ++revision;
}

void Session::ensureExportOrder(Book leftBook)
{
    if (!hasExportOrder())
        resetExportOrder(leftBook);
}

void Session::setDeleted(const PageRef &page, bool deleted)
{
    if (deleted) {
        deletedPages.insert(page);
        savedPages.remove(page);
    } else {
        deletedPages.remove(page);
    }
}

void Session::setSaved(const PageRef &page, bool saved)
{
    if (saved) {
        savedPages.insert(page);
        deletedPages.remove(page);
    } else {
        savedPages.remove(page);
    }
}

void Session::setDeletedPages(const QSet<PageRef> &pages)
{
    deletedPages = pages;
    // Deletion wins over a saved mark from a hand-edited or damaged file.
    savedPages.subtract(deletedPages);
}

void Session::setSavedPages(const QSet<PageRef> &pages)
{
    savedPages = pages;
    savedPages.subtract(deletedPages);
}

void Session::setMark(const PageRef &page, bool deleted, bool saved)
{
    deletedPages.remove(page);
    savedPages.remove(page);
    if (deleted)
        deletedPages.insert(page);
    else if (saved)
        savedPages.insert(page);
}

void Session::setMistake(int pageA, int pageB, bool mistake)
{
    // Stored as the pair was named, in book order: (A3, B5) and (A5, B3) are two different
    // pairs, so the two numbers must not be sorted.
    const QPair<int, int> pair(pageA, pageB);
    if (mistake)
        mistakeRows.insert(pair);
    else
        mistakeRows.remove(pair);
}

bool Session::isMistake(int pageA, int pageB) const
{
    return mistakeRows.contains({ pageA, pageB });
}

}
}
}

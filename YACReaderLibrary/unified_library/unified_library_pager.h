#ifndef UNIFIED_LIBRARY_PAGER_H
#define UNIFIED_LIBRARY_PAGER_H

#include "unified_library_order.h"

#include <QList>

namespace UnifiedLibrary {

// Turns the global row order into pages. The order itself is built once by OrderBuilder;
// paging is then a slice, so a page never depends on the rows before it.
class Pager
{
public:
    static constexpr int DefaultPageSize = 500;

    Pager() = default;
    explicit Pager(int pageSize);
    Pager(const QList<RowRef> &order, int pageSize = DefaultPageSize);

    int rowCount() const { return static_cast<int>(order.size()); }
    int pageSize() const { return size; }
    // The whole order, which the reader needs to jump to a random row of it.
    const QList<RowRef> &rows() const { return order; }
    // at least one page, so that an empty library still shows an empty first page
    int pageCount() const;
    int page() const { return pageNumber; }
    bool atFirstPage() const { return pageNumber == 0; }
    bool atLastPage() const { return pageNumber + 1 >= pageCount(); }

    // The rows of the current page. Empty when there is no row at all.
    QList<RowRef> currentRows() const;

    // The rows of the page `index` is on, with one page on each side, clamped to the
    // order. The reader uses it so that a page boundary does not end the list.
    QList<RowRef> rowsAround(int index) const;
    // The index of the first row `rowsAround(index)` returns.
    int windowStart(int index) const;

    // Clamp to the last page; returns whether the page changed.
    bool setPage(int page);
    bool next();
    bool previous();

    // Replaces the order after a rebuild, keeping the first visible row on screen when it
    // is still there. Without that, every library update would throw the user back to the
    // first page.
    void setOrder(const QList<RowRef> &order);

    // Changes how many rows a page holds. The row that was at the top of the page is kept
    // on screen, on whichever page now holds it. A size below one counts as one.
    void setPageSize(int pageSize);

    // Puts `row` on screen; false when the row is no longer part of the order.
    bool showRow(const RowRef &row);
    int indexOf(const RowRef &row) const;

private:
    int pageStart() const { return pageNumber * size; }
    int clampPage(int page) const;

    QList<RowRef> order;
    int pageNumber = 0;
    int size = DefaultPageSize;
};

}

#endif // UNIFIED_LIBRARY_PAGER_H

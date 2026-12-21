#include "unified_library_pager.h"

#include <algorithm>

namespace UnifiedLibrary {

Pager::Pager(int pageSize)
    : size(std::max(1, pageSize))
{
}

Pager::Pager(const QList<RowRef> &order, int pageSize)
    : order(order), size(std::max(1, pageSize))
{
}

int Pager::pageCount() const
{
    if (order.isEmpty())
        return 1;
    return static_cast<int>((order.size() + size - 1) / size);
}

QList<RowRef> Pager::currentRows() const
{
    if (order.isEmpty())
        return { };
    return order.mid(pageStart(), size);
}

QList<RowRef> Pager::rowsAround(int index) const
{
    if (index < 0 || index >= order.size())
        return { };

    const int page = index / size;
    const int firstPage = std::max(0, page - 1);
    const int lastPageExclusive = std::min(pageCount(), page + 2);

    return order.mid(firstPage * size, (lastPageExclusive - firstPage) * size);
}

int Pager::windowStart(int index) const
{
    if (index < 0 || index >= order.size())
        return -1;

    return std::max(0, index / size - 1) * size;
}

bool Pager::setPage(int page)
{
    const auto clamped = clampPage(page);
    if (clamped == pageNumber)
        return false;

    pageNumber = clamped;
    return true;
}

bool Pager::next()
{
    return setPage(pageNumber + 1);
}

bool Pager::previous()
{
    return setPage(pageNumber - 1);
}

void Pager::setOrder(const QList<RowRef> &newOrder)
{
    const auto anchor = order.isEmpty() ? std::optional<RowRef>() : std::optional<RowRef>(order.at(pageStart()));

    order = newOrder;

    if (anchor) {
        const auto index = indexOf(*anchor);
        if (index >= 0) {
            pageNumber = index / size;
            return;
        }
    }

    pageNumber = clampPage(pageNumber);
}

void Pager::setPageSize(int pageSize)
{
    pageSize = std::max(1, pageSize);
    if (pageSize == size)
        return;

    const auto anchor = order.isEmpty() ? std::optional<RowRef>() : std::optional<RowRef>(order.at(pageStart()));
    size = pageSize;

    const auto index = anchor ? indexOf(*anchor) : -1;
    pageNumber = index >= 0 ? index / size : clampPage(pageNumber);
}

bool Pager::showRow(const RowRef &row)
{
    const auto index = indexOf(row);
    if (index < 0)
        return false;

    pageNumber = index / size;
    return true;
}

int Pager::indexOf(const RowRef &row) const
{
    // A rebuild is rare and the array is compact, so a scan is enough. If this ever shows
    // up in a profile, keep a hash of the row identity next to the order.
    const auto found = std::find(order.cbegin(), order.cend(), row);
    return found == order.cend() ? -1 : static_cast<int>(found - order.cbegin());
}

int Pager::clampPage(int page) const
{
    return std::clamp(page, 0, pageCount() - 1);
}

}

#include "page_edit_segments.h"

#include <QDir>
#include <QFileInfo>

#include <algorithm>

namespace YACReader {
namespace PageEdit {

QString Segments::keyForPath(const QString &path)
{
    if (path.isEmpty()) {
        return QString();
    }
    return QDir::cleanPath(QFileInfo(path).absoluteFilePath());
}

QList<Range> &Segments::rangesFor(const QString &path)
{
    return byFile[keyForPath(path)];
}

QList<Range> Segments::ranges(const QString &path) const
{
    return byFile.value(keyForPath(path));
}

int Segments::openRangeStart(const QString &path) const
{
    const QList<Range> list = byFile.value(keyForPath(path));
    for (const Range &range : list) {
        if (!range.closed()) {
            return range.first;
        }
    }
    return -1;
}

int Segments::closedRangeCount(const QString &path) const
{
    int count = 0;
    for (const Range &range : byFile.value(keyForPath(path))) {
        if (range.closed()) {
            ++count;
        }
    }
    return count;
}

bool Segments::setIn(const QString &path, int page)
{
    const QString key = keyForPath(path);
    if (key.isEmpty() || page < 0) {
        return false;
    }

    QList<Range> &list = rangesFor(key);
    for (Range &range : list) {
        if (!range.closed()) {
            // The open range takes the new in point: `I` on another page is a
            // correction, not a second range, until the out point closes it.
            range.first = page;
            std::sort(list.begin(), list.end(), [](const Range &a, const Range &b) {
                return a.first < b.first;
            });
            return true;
        }
    }

    Range range;
    range.first = page;
    list.append(range);
    std::sort(list.begin(), list.end(), [](const Range &a, const Range &b) {
        return a.first < b.first;
    });
    return true;
}

bool Segments::setOut(const QString &path, int page)
{
    const QString key = keyForPath(path);
    if (key.isEmpty() || page < 0) {
        return false;
    }

    const auto it = byFile.find(key);
    if (it == byFile.end()) {
        return false;
    }
    QList<Range> &list = it.value();

    for (Range &range : list) {
        if (!range.closed()) {
            if (page < range.first) {
                return false;
            }
            range.last = page;
            return true;
        }
    }

    // No open range: `O` moves the out point of the range that holds the page,
    // or of the last one before it. This is how a closed range is corrected
    // without opening a second one.
    Range *target = nullptr;
    for (Range &range : list) {
        if (range.first > page) {
            break;
        }
        target = &range;
    }
    if (target == nullptr) {
        return false;
    }
    target->last = std::max(target->last, page);
    return true;
}

bool Segments::removeOpenRange(const QString &path)
{
    const QString key = keyForPath(path);
    const auto it = byFile.find(key);
    if (it == byFile.end()) {
        return false;
    }
    QList<Range> &list = it.value();
    for (auto range = list.begin(); range != list.end(); ++range) {
        if (!range->closed()) {
            list.erase(range);
            if (list.isEmpty()) {
                byFile.erase(it);
            }
            return true;
        }
    }
    return false;
}

bool Segments::removeRange(const QString &path, int first, int last)
{
    const QString key = keyForPath(path);
    const auto it = byFile.find(key);
    if (it == byFile.end()) {
        return false;
    }
    QList<Range> &list = it.value();
    for (auto range = list.begin(); range != list.end(); ++range) {
        if (range->first == first && range->last == last) {
            list.erase(range);
            if (list.isEmpty()) {
                byFile.erase(it);
            }
            return true;
        }
    }
    return false;
}

bool Segments::splitRangeAt(const QString &path, int first, int last, int page)
{
    const QString key = keyForPath(path);
    const auto it = byFile.find(key);
    if (it == byFile.end()) {
        return false;
    }
    QList<Range> &list = it.value();
    for (int index = 0; index < list.size(); ++index) {
        Range &range = list[index];
        if (range.first != first || range.last != last || !range.closed()) {
            continue;
        }
        // page-edit: the last page is a split point too, so a range of two pages
        // can be cut in half; the page on screen then starts the second half.
        // `range.first` stays refused, because the head before it would be empty.
        if (page <= range.first || page > range.last) {
            return false;
        }
        range.last = page - 1;
        // The list is sorted by its first page and the head keeps the old one,
        // so the tail goes right after it.
        list.insert(index + 1, Range { page, last });
        return true;
    }
    return false;
}

void Segments::clearBook(const QString &path)
{
    byFile.remove(keyForPath(path));
}

void Segments::clear()
{
    byFile.clear();
}

void Segments::clampToPageCount(const QString &path, int pageCount)
{
    const QString key = keyForPath(path);
    const auto it = byFile.find(key);
    if (it == byFile.end()) {
        return;
    }

    QList<Range> &list = it.value();
    for (auto range = list.begin(); range != list.end();) {
        if (range->first >= pageCount) {
            range = list.erase(range);
            continue;
        }
        if (range->closed() && range->last >= pageCount) {
            range->last = pageCount - 1;
        }
        ++range;
    }
    if (list.isEmpty()) {
        byFile.erase(it);
    }
}

QStringList Segments::books() const
{
    QStringList paths = byFile.keys();
    std::sort(paths.begin(), paths.end());
    return paths;
}

void Segments::setRanges(const QString &path, const QList<Range> &ranges)
{
    const QString key = keyForPath(path);
    if (key.isEmpty()) {
        return;
    }
    QList<Range> list = ranges;
    std::sort(list.begin(), list.end(), [](const Range &a, const Range &b) {
        return a.first < b.first;
    });
    if (list.isEmpty()) {
        byFile.remove(key);
    } else {
        byFile.insert(key, list);
    }
}

} // namespace PageEdit
} // namespace YACReader

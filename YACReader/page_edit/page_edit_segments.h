#ifndef YACREADER_PAGE_EDIT_SEGMENTS_H
#define YACREADER_PAGE_EDIT_SEGMENTS_H

#include <QHash>
#include <QList>
#include <QString>
#include <QStringList>

namespace YACReader {
namespace PageEdit {

// One in/out range of pages the reader wants to keep. `last` is -1 while the
// range is open (the in point was set, the out point not yet), which is how the
// rail shows a range that cannot be saved yet.
struct Range {
    int first = 0;
    int last = -1;

    bool closed() const { return last >= first; }
    int length() const { return closed() ? last - first + 1 : 0; }

    // Two ranges are the same mark when both bounds match, which is what the
    // undo history compares a whole plan with.
    bool operator==(const Range &other) const = default;
};

// The in/out ranges of each book, keyed by the absolute path of the file. The
// ranges are kept per book for the same reason the removal marks are: leaving a
// book and coming back finds the plan again, and a save only ever names one book.
class Segments
{
public:
    // The key of a book is its absolute, cleaned path.
    static QString keyForPath(const QString &path);

    bool isEmpty() const { return byFile.isEmpty(); }
    // Sorted by their first page. The list is empty when the book has no range.
    QList<Range> ranges(const QString &path) const;
    // The first page of the range waiting for its out point, -1 when there is none.
    int openRangeStart(const QString &path) const;
    int closedRangeCount(const QString &path) const;

    // `I`: sets the in point of the open range, or opens a new one. Moving the
    // in point of an open range is the same call, which is what makes a wrong
    // press correctable before the out point is set.
    bool setIn(const QString &path, int page);
    // `O`: closes the open range, or moves the out point of the range that holds
    // `page`. False when there is no range, or when `page` is before its start.
    bool setOut(const QString &path, int page);

    bool removeOpenRange(const QString &path);
    // Removes the range that matches both bounds. The segment list is rebuilt
    // from the model on every change, so two bounds name one row even when two
    // ranges share a start.
    bool removeRange(const QString &path, int first, int last);
    // Splits the closed range [first,last] at `page`: [first,page-1] and
    // [page,last]. `page` may be the last page, so two pages can be split in
    // half, but not the first one: the head before it would be empty.
    // False when the range is not there, is open, or `page` is not after its first.
    bool splitRangeAt(const QString &path, int first, int last, int page);
    void clearBook(const QString &path);
    void clear();

    // Drops pages at or past `pageCount`: the book was replaced by a shorter one.
    void clampToPageCount(const QString &path, int pageCount);

    // Books with at least one range, sorted by path.
    QStringList books() const;

    // The whole table, for the plan store. Ranges are sorted and cleaned.
    QHash<QString, QList<Range>> allRanges() const { return byFile; }
    void setRanges(const QString &path, const QList<Range> &ranges);

private:
    QList<Range> &rangesFor(const QString &path);

    QHash<QString, QList<Range>> byFile;
};

} // namespace PageEdit
} // namespace YACReader

#endif // YACREADER_PAGE_EDIT_SEGMENTS_H

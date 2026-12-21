#ifndef YACREADER_PAGE_EDIT_MARKS_H
#define YACREADER_PAGE_EDIT_MARKS_H

#include <QHash>
#include <QSet>
#include <QString>
#include <QStringList>

namespace YACReader {
namespace PageEdit {

// The pages the user marked for removal, per book. Marks are kept per file so
// leaving a book and coming back finds them again; only one book is saved at a
// time, which is why the counts are offered per file and in total.
class Marks
{
public:
    // The key of a book is its absolute, cleaned path.
    static QString keyForPath(const QString &path);

    bool isEmpty() const { return byFile.isEmpty(); }
    bool contains(const QString &path, int page) const;
    // Sorted, so the dialog lists pages in reading order.
    QList<int> pages(const QString &path) const;
    int count(const QString &path) const;
    int filesWithMarks() const { return byFile.size(); }
    int total() const;

    // Returns true when the page is marked after the call.
    bool toggle(const QString &path, int page);
    void setMarked(const QString &path, int page, bool marked);
    void setPages(const QString &path, const QSet<int> &pages);
    void clearBook(const QString &path);
    void clear();

    // Drops marks at or past `pageCount`: the book was replaced by a shorter one.
    void clampToPageCount(const QString &path, int pageCount);

    // Books with marks, sorted by path. The status bar names them when a save
    // leaves marks behind.
    QStringList books() const;

private:
    QHash<QString, QSet<int>> byFile;
};

} // namespace PageEdit
} // namespace YACReader

#endif // YACREADER_PAGE_EDIT_MARKS_H

#include "page_edit_marks.h"

#include <QDir>
#include <QFileInfo>

#include <algorithm>

namespace YACReader {
namespace PageEdit {

QString Marks::keyForPath(const QString &path)
{
    if (path.isEmpty()) {
        return QString();
    }
    return QDir::cleanPath(QFileInfo(path).absoluteFilePath());
}

bool Marks::contains(const QString &path, int page) const
{
    const auto it = byFile.constFind(keyForPath(path));
    return it != byFile.cend() && it.value().contains(page);
}

QList<int> Marks::pages(const QString &path) const
{
    const auto it = byFile.constFind(keyForPath(path));
    if (it == byFile.cend()) {
        return { };
    }
    QList<int> pages = it.value().values();
    std::sort(pages.begin(), pages.end());
    return pages;
}

int Marks::count(const QString &path) const
{
    const auto it = byFile.constFind(keyForPath(path));
    return it == byFile.cend() ? 0 : it.value().size();
}

int Marks::total() const
{
    int total = 0;
    for (const QSet<int> &pages : byFile) {
        total += pages.size();
    }
    return total;
}

bool Marks::toggle(const QString &path, int page)
{
    const QString key = keyForPath(path);
    if (key.isEmpty() || page < 0) {
        return false;
    }
    QSet<int> &pages = byFile[key];
    const bool marked = !pages.contains(page);
    if (marked) {
        pages.insert(page);
    } else {
        pages.remove(page);
    }
    if (pages.isEmpty()) {
        byFile.remove(key);
    }
    return marked;
}

void Marks::setMarked(const QString &path, int page, bool marked)
{
    if (contains(path, page) != marked) {
        toggle(path, page);
    }
}

void Marks::setPages(const QString &path, const QSet<int> &pages)
{
    const QString key = keyForPath(path);
    if (key.isEmpty()) {
        return;
    }
    if (pages.isEmpty()) {
        byFile.remove(key);
    } else {
        byFile.insert(key, pages);
    }
}

void Marks::clearBook(const QString &path)
{
    byFile.remove(keyForPath(path));
}

void Marks::clear()
{
    byFile.clear();
}

void Marks::clampToPageCount(const QString &path, int pageCount)
{
    const QString key = keyForPath(path);
    const auto it = byFile.find(key);
    if (it == byFile.end()) {
        return;
    }
    QSet<int> &pages = it.value();
    for (auto page = pages.begin(); page != pages.end();) {
        if (*page >= pageCount) {
            page = pages.erase(page);
        } else {
            ++page;
        }
    }
    if (pages.isEmpty()) {
        byFile.remove(key);
    }
}

QStringList Marks::books() const
{
    QStringList paths = byFile.keys();
    std::sort(paths.begin(), paths.end());
    return paths;
}

} // namespace PageEdit
} // namespace YACReader

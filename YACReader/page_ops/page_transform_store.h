#ifndef YACREADER_PAGE_OPS_PAGE_TRANSFORM_STORE_H
#define YACREADER_PAGE_OPS_PAGE_TRANSFORM_STORE_H

#include <QHash>
#include <QString>

namespace YACReader {
namespace PageOps {

// Where the orientation of a book's pages belongs. A comic of a library is
// stored in that library's database, keyed by its comic_info row: the
// orientation belongs to the content, so replacing the file keeps it.
// `comicInfoId` is zero for a comic opened on its own, and the marks then live
// in the reader's settings folder.
struct PageTransformKey {
    QString comicPath;
    QString libraryRoot;
    qint64 comicInfoId = 0;

    bool usesDatabase() const { return !libraryRoot.isEmpty() && comicInfoId > 0; }
};

// The orientation of the pages of one book: a page index (0-based, the way the
// reader counts them) to the 0..7 bit encoding of `webtoon_transform.h`. A page
// that is not named is upright.
//
// A slice of a webtoon keeps its own mark in the webtoon state, so this store
// only has the page-level orientation: a page manga, a spread, a webtoon read
// as whole pages, or the fallback a slice without a mark of its own uses.
class PageTransformStore
{
public:
    static QHash<int, quint8> load(const PageTransformKey &key);
    // Replaces every row the book has. An empty map forgets the whole book.
    static bool save(const PageTransformKey &key, const QHash<int, quint8> &transforms);
    static void clear(const PageTransformKey &key);

    static QString directory();
    // Tests write into a temporary directory instead of the real profile.
    static void setDirectoryForTesting(const QString &directory);
    static void clearDirectoryOverride();
};

} // namespace PageOps
} // namespace YACReader

#endif // YACREADER_PAGE_OPS_PAGE_TRANSFORM_STORE_H

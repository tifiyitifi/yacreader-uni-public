#ifndef YACREADER_COMPARE_DUPL_COMIC_PAGE_SOURCE_H
#define YACREADER_COMPARE_DUPL_COMIC_PAGE_SOURCE_H

#include "dupl_analyzer.h"

class Comic;

namespace YACReader {
namespace Compare {
namespace Dupl {

// The raw pages of a comic, decoded on demand. Both archive pages and PDF pages are stored
// as encoded bytes in the comic (PDFComic::renderPage writes the rendered page back), so
// QImageReader covers both.
//
// The comic has to be loaded and must not be written while a run lasts: the analyzer reads
// it from a worker thread. A page that is not there (a PDF page that has not been rendered
// yet, a damaged entry) comes back null and is reported as a skipped page.
class ComicPageSource : public PageSource
{
public:
    explicit ComicPageSource(Comic *comic);

    int pageCount() const override;
    QImage pageImage(int page) override;

private:
    Comic *comic = nullptr;
};

}
}
}

#endif // YACREADER_COMPARE_DUPL_COMIC_PAGE_SOURCE_H

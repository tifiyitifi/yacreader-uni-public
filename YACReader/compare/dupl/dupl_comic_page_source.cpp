#include "dupl_comic_page_source.h"

#include "comic.h"

#include <QBuffer>
#include <QImageReader>

namespace YACReader {
namespace Compare {
namespace Dupl {

ComicPageSource::ComicPageSource(Comic *comic)
    : comic(comic)
{
}

int ComicPageSource::pageCount() const
{
    if (comic == nullptr) {
        return 0;
    }
    return static_cast<int>(comic->numPages());
}

QImage ComicPageSource::pageImage(int page)
{
    if (comic == nullptr || page < 0 || page >= pageCount()) {
        return QImage();
    }

    const QByteArray data = comic->getRawPage(page);
    if (data.isEmpty()) {
        return QImage();
    }

    QBuffer buffer;
    buffer.setData(data);
    if (!buffer.open(QIODevice::ReadOnly)) {
        return QImage();
    }

    QImageReader reader(&buffer);
    reader.setAutoTransform(false);
    return reader.read();
}

}
}
}

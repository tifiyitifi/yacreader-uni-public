#include "dupl_snapshot_page_source.h"

#include <QBuffer>
#include <QImageReader>

#include <utility>

namespace YACReader {
namespace Compare {
namespace Dupl {

SnapshotPageSource::SnapshotPageSource(QVector<QByteArray> pages)
    : pages(std::move(pages))
{
}

int SnapshotPageSource::pageCount() const
{
    return int(pages.size());
}

QImage SnapshotPageSource::pageImage(int page)
{
    if (page < 0 || page >= int(pages.size())) {
        return QImage();
    }

    // Take the bytes out of the snapshot instead of copying them: a run only reads a page
    // once, and a big archive should not be held twice while it lasts.
    QByteArray data;
    data.swap(pages[page]);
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

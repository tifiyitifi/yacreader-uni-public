#ifndef YACREADER_COMPARE_DUPL_SNAPSHOT_PAGE_SOURCE_H
#define YACREADER_COMPARE_DUPL_SNAPSHOT_PAGE_SOURCE_H

#include "dupl_analyzer.h"

#include <QByteArray>
#include <QVector>

namespace YACReader {
namespace Compare {
namespace Dupl {

// The encoded pages of one comic, copied before the run starts.
//
// The reader owns the comic and shows it on the GUI thread; the analyzer decodes in a worker
// thread. Copying the compressed bytes on the GUI thread (Viewer::rawPage) is what makes the
// two safe to run at the same time: the worker never touches the comic, and a book that is
// swapped or closed under a run only leaves the snapshot to be dropped.
//
// Archives hold the file bytes and PDFs hold the rendered page saved as JPEG, so
// QImageReader reads both. A page that was never rendered or cannot be read is null, which
// the run reports as skipped. Each page is released once it has been read, so the peak of a
// run is about one book's compressed bytes.
class SnapshotPageSource : public PageSource
{
public:
    explicit SnapshotPageSource(QVector<QByteArray> pages = QVector<QByteArray>());

    int pageCount() const override;
    QImage pageImage(int page) override;

private:
    QVector<QByteArray> pages;
};

}
}
}

#endif // YACREADER_COMPARE_DUPL_SNAPSHOT_PAGE_SOURCE_H

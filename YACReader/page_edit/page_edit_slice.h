#ifndef YACREADER_PAGE_EDIT_SLICE_H
#define YACREADER_PAGE_EDIT_SLICE_H

#include <QVector>
#include <QtGlobal>

namespace YACReader {
namespace PageEdit {

// One horizontal band of a stored source page, in the page's own pixel
// coordinates. Whole rows: `bottom` is exclusive.
struct Band {
    int sourcePage = 0;
    int top = 0;
    int bottom = 0;

    bool operator==(const Band &) const = default;
};

// One page of a sliced webtoon, as the reader sees it: the bands of the source
// pages that make it, in reading order, and the orientation it was turned to.
// A page the slicer left whole is one band covering its source page.
struct SliceUnit {
    QVector<Band> bands;
    quint8 transform = 0;

    bool operator==(const SliceUnit &) const = default;
};

} // namespace PageEdit
} // namespace YACReader

#endif // YACREADER_PAGE_EDIT_SLICE_H

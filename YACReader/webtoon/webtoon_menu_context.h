#ifndef WEBTOON_MENU_CONTEXT_H
#define WEBTOON_MENU_CONTEXT_H

#include <QMetaType>
#include <QtGlobal>

namespace Webtoon {

// What the pointer is on when the page menu is opened over the manual cut.
// The overlay fills it; the window turns it into the entries that act on that
// row. `lineKind` is the overlay's own list: 0 automatic, 1 disabled, 2 user,
// -1 no line under the pointer.
struct MenuContext {
    qint32 page = -1;
    int row = -1;
    bool drawable = false;
    int lineRow = -1;
    int lineKind = -1;
    bool onCompressedBand = false;
    int compressedTop = -1;
    int compressedBottom = -1;
    bool onRegion = false;
    int regionTop = -1;
    int regionBottom = -1;
    bool regionDiscarded = false;
    bool canSetCurrentRegion = false;
};

} // namespace Webtoon

Q_DECLARE_METATYPE(Webtoon::MenuContext)

#endif // WEBTOON_MENU_CONTEXT_H

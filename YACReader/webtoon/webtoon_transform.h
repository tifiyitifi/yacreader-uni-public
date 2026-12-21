#ifndef WEBTOON_TRANSFORM_H
#define WEBTOON_TRANSFORM_H

#include <QtGlobal>

namespace Webtoon {

// One of the eight orientations of a square: a rotation of 0, 90, 180 or 270
// degrees clockwise (the low two bits) combined with a mirror (bit 2). 0 is the
// page as stored. The reader builds it from the buttons of the floating panel,
// so the same drawing can be turned and flipped without the book rotation.
//
// The state is a transform of the picture: `rotation` is applied after the
// mirror, and both are in the page's own coordinate system. Pressing a button
// applies its operation to the picture the reader sees now, which is why the
// mirror also reverses an existing rotation.
enum class PageTransform {
    FlipHorizontal,
    FlipVertical,
    RotateClockwise,
    RotateCounterClockwise,
    Rotate180,
    Reset
};

constexpr quint8 kTransformUpright = 0;
constexpr quint8 kTransformMirrored = 4;

inline int transformRotation(quint8 transform)
{
    return transform & 3;
}

inline bool transformMirrored(quint8 transform)
{
    return (transform & kTransformMirrored) != 0;
}

// The state after `operation` is applied to the picture `transform` shows.
// Two mirrors in a row cancel, as they do in an image editor.
inline quint8 composeTransform(quint8 transform, PageTransform operation)
{
    int rotation = transformRotation(transform);
    bool mirrored = transformMirrored(transform);
    switch (operation) {
    case PageTransform::FlipHorizontal:
        rotation = (4 - rotation) % 4;
        mirrored = !mirrored;
        break;
    case PageTransform::FlipVertical:
        rotation = (6 - rotation) % 4;
        mirrored = !mirrored;
        break;
    case PageTransform::RotateClockwise:
        rotation = (rotation + 1) % 4;
        break;
    case PageTransform::RotateCounterClockwise:
        rotation = (rotation + 3) % 4;
        break;
    case PageTransform::Rotate180:
        rotation = (rotation + 2) % 4;
        break;
    case PageTransform::Reset:
        rotation = 0;
        mirrored = false;
        break;
    }
    return quint8(rotation + (mirrored ? kTransformMirrored : 0));
}

} // namespace Webtoon

#endif // WEBTOON_TRANSFORM_H

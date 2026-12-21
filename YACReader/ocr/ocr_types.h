#ifndef OCR_TYPES_H
#define OCR_TYPES_H

#include <QMetaType>
#include <QPointF>
#include <QRectF>
#include <QString>
#include <QVector>

namespace Ocr {

// One text block returned by the recognizer. `box` keeps the four corners in
// the coordinates of the image that was sent to the worker; `bounds()` is the
// axis-aligned rectangle used for ordering.
struct Block {
    QVector<QPointF> box;
    QString text;
    double score = 0.0;

    QRectF bounds() const;
    bool isVertical(double ratio = 1.5) const;
};

enum class Direction {
    Auto,
    Horizontal,
    Vertical
};

// What the caller may tune per request. RapidOCR caps the long side at 2000
// pixels internally, so a selection longer than that is split into overlapping
// tiles before it reaches the recognizer.
struct Options {
    Direction direction = Direction::Auto;
    int maxSide = 2000;
    int overlap = 100;
};

// What came back from one worker request.
struct Result {
    QVector<Block> blocks;
    int tiles = 0;
    qint64 elapsedMs = 0;
    QString model;
};

} // namespace Ocr

Q_DECLARE_METATYPE(Ocr::Block)
Q_DECLARE_METATYPE(Ocr::Result)

#endif // OCR_TYPES_H

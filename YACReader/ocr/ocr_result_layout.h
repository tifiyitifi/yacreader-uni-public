#ifndef OCR_RESULT_LAYOUT_H
#define OCR_RESULT_LAYOUT_H

#include "ocr_types.h"

namespace Ocr {

// Dominant orientation of a result, measured by covered area.
Direction dominantDirection(const QVector<Block> &blocks);

// Reading order. Auto picks the dominant direction. Vertical orders columns
// right to left and blocks inside a column top to bottom; Horizontal orders
// rows top to bottom and blocks inside a row left to right. A mixed page keeps
// the dominant group in that order and appends the other group afterwards.
QVector<Block> sortBlocks(QVector<Block> blocks, Direction direction = Direction::Auto);

// Drops blocks repeated by neighbouring tiles, keeping the higher score.
void dedupeBlocks(QVector<Block> *blocks);

} // namespace Ocr

#endif // OCR_RESULT_LAYOUT_H

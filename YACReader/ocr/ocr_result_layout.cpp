#include "ocr_result_layout.h"

#include <QtGlobal>

#include <algorithm>

namespace Ocr {
namespace {

qreal coveredArea(const QRectF &rect)
{
    return qMax<qreal>(1.0, rect.width() * rect.height());
}

bool strongHorizontal(const Block &block)
{
    const QRectF rect = block.bounds();
    return rect.width() >= rect.height() * 1.5;
}

// Centre points of the columns/rows, clustered from the blocks that are
// unambiguously vertical/horizontal. Square-ish glyph boxes and wide sound
// effects are deliberately left out: they would otherwise bridge two columns.
//
// How close two centres must be is decided by the *smaller* of the two blocks,
// not by a page-wide average. A big sound effect beside small dialogue is as
// close as the dialogue allows: half a line height, not half the effect's. With
// an average, a few large boxes made the band tall enough to chain several
// stacked dialogue lines into one row, and the row was then read left to right,
// longest line first (N33).
QVector<qreal> clusterCentres(const QVector<Block> &blocks, bool vertical)
{
    struct Entry {
        qreal value;
        qreal size;
    };
    QVector<Entry> entries;
    entries.reserve(blocks.size());
    for (const Block &block : blocks) {
        const QRectF rect = block.bounds();
        entries.append({ vertical ? rect.center().x() : rect.center().y(),
                         vertical ? rect.width() : rect.height() });
    }
    std::sort(entries.begin(), entries.end(), [](const Entry &left, const Entry &right) {
        return left.value < right.value;
    });

    struct Cluster {
        qreal sum = 0.0;
        int count = 0;
        qreal smallest = 0.0;
        qreal centre() const { return sum / count; }
    };

    QVector<Cluster> clusters;
    for (const Entry &entry : entries) {
        if (!clusters.isEmpty()) {
            const qreal tolerance = qMax<qreal>(4.0, qMin(entry.size, clusters.last().smallest) * 0.5);
            if (entry.value - clusters.last().centre() <= tolerance) {
                Cluster &cluster = clusters.last();
                cluster.sum += entry.value;
                ++cluster.count;
                cluster.smallest = qMin(cluster.smallest, entry.size);
                continue;
            }
        }
        clusters.append({ entry.value, 1, entry.size });
    }

    QVector<qreal> centres;
    centres.reserve(clusters.size());
    for (const Cluster &cluster : clusters) {
        centres.append(cluster.centre());
    }
    return centres;
}

int nearestCentre(const QVector<qreal> &centres, qreal value)
{
    int best = 0;
    qreal bestDistance = qAbs(value - centres.first());
    for (int index = 1; index < centres.size(); ++index) {
        const qreal distance = qAbs(value - centres.at(index));
        if (distance < bestDistance) {
            best = index;
            bestDistance = distance;
        }
    }
    return best;
}

QVector<QVector<Block>> groupColumns(const QVector<Block> &blocks)
{
    QVector<QVector<Block>> columns;
    if (blocks.isEmpty()) {
        return columns;
    }

    // Square glyph boxes still belong to a column, so only wide horizontal
    // blocks are kept out: they are the ones that would span several columns.
    QVector<Block> anchors;
    for (const Block &block : blocks) {
        if (!strongHorizontal(block)) {
            anchors.append(block);
        }
    }
    if (anchors.isEmpty()) {
        anchors = blocks;
    }

    const QVector<qreal> centres = clusterCentres(anchors, true);
    columns.resize(centres.size());
    for (const Block &block : blocks) {
        columns[nearestCentre(centres, block.bounds().center().x())].append(block);
    }

    // Vertical reading goes right to left.
    QVector<int> order;
    order.reserve(centres.size());
    for (int index = 0; index < centres.size(); ++index) {
        order.append(index);
    }
    std::sort(order.begin(), order.end(), [&centres](int left, int right) {
        return centres.at(left) > centres.at(right);
    });

    QVector<QVector<Block>> ordered;
    ordered.reserve(columns.size());
    for (int index : order) {
        QVector<Block> &column = columns[index];
        std::sort(column.begin(), column.end(), [](const Block &left, const Block &right) {
            const QRectF a = left.bounds();
            const QRectF b = right.bounds();
            if (a.top() != b.top()) {
                return a.top() < b.top();
            }
            return a.left() > b.left();
        });
        ordered.append(column);
    }
    return ordered;
}

QVector<QVector<Block>> groupRows(const QVector<Block> &blocks)
{
    QVector<QVector<Block>> rows;
    if (blocks.isEmpty()) {
        return rows;
    }

    // As above, square glyph boxes belong to a row; tall vertical blocks do
    // not, because they would span several rows.
    QVector<Block> anchors;
    for (const Block &block : blocks) {
        if (!block.isVertical()) {
            anchors.append(block);
        }
    }
    if (anchors.isEmpty()) {
        anchors = blocks;
    }

    const QVector<qreal> centres = clusterCentres(anchors, false);
    rows.resize(centres.size());
    for (const Block &block : blocks) {
        rows[nearestCentre(centres, block.bounds().center().y())].append(block);
    }

    QVector<int> order;
    order.reserve(centres.size());
    for (int index = 0; index < centres.size(); ++index) {
        order.append(index);
    }
    std::sort(order.begin(), order.end(), [&centres](int left, int right) {
        return centres.at(left) < centres.at(right);
    });

    QVector<QVector<Block>> ordered;
    ordered.reserve(rows.size());
    for (int index : order) {
        QVector<Block> &row = rows[index];
        std::sort(row.begin(), row.end(), [](const Block &left, const Block &right) {
            const QRectF a = left.bounds();
            const QRectF b = right.bounds();
            if (a.left() != b.left()) {
                return a.left() < b.left();
            }
            return a.top() < b.top();
        });
        ordered.append(row);
    }
    return ordered;
}

QVector<Block> sortVertical(const QVector<Block> &blocks)
{
    QVector<Block> ordered;
    const QVector<QVector<Block>> columns = groupColumns(blocks);
    for (const QVector<Block> &column : columns) {
        ordered += column;
    }
    return ordered;
}

QVector<Block> sortHorizontal(const QVector<Block> &blocks)
{
    QVector<Block> ordered;
    const QVector<QVector<Block>> rows = groupRows(blocks);
    for (const QVector<Block> &row : rows) {
        ordered += row;
    }
    return ordered;
}

qreal intersectionOverUnion(const QRectF &left, const QRectF &right)
{
    const QRectF intersection = left.intersected(right);
    if (intersection.isEmpty()) {
        return 0.0;
    }
    const qreal overlap = intersection.width() * intersection.height();
    const qreal total = coveredArea(left) + coveredArea(right) - overlap;
    return total > 0.0 ? overlap / total : 0.0;
}

QString withoutSpaces(const QString &text)
{
    QString copy;
    copy.reserve(text.size());
    for (const QChar character : text) {
        if (!character.isSpace()) {
            copy.append(character);
        }
    }
    return copy;
}

} // namespace

QRectF Block::bounds() const
{
    if (box.isEmpty()) {
        return QRectF();
    }
    qreal left = box.first().x();
    qreal right = left;
    qreal top = box.first().y();
    qreal bottom = top;
    for (const QPointF &point : box) {
        left = qMin(left, point.x());
        right = qMax(right, point.x());
        top = qMin(top, point.y());
        bottom = qMax(bottom, point.y());
    }
    return QRectF(QPointF(left, top), QPointF(right, bottom));
}

bool Block::isVertical(double ratio) const
{
    const QRectF rect = bounds();
    return rect.height() >= rect.width() * ratio;
}

Direction dominantDirection(const QVector<Block> &blocks)
{
    int verticalCount = 0;
    int horizontalCount = 0;
    for (const Block &block : blocks) {
        if (block.isVertical()) {
            ++verticalCount;
        } else if (strongHorizontal(block)) {
            ++horizontalCount;
        }
    }

    // A page of square glyph boxes has no strong signal; vertical Chinese is
    // the primary use case, so that is the default.
    return verticalCount >= horizontalCount ? Direction::Vertical : Direction::Horizontal;
}

QVector<Block> sortBlocks(QVector<Block> blocks, Direction direction)
{
    if (blocks.size() <= 1) {
        return blocks;
    }
    if (direction == Direction::Auto) {
        direction = dominantDirection(blocks);
    }

    QVector<Block> vertical;
    QVector<Block> horizontal;
    QVector<Block> square;
    for (const Block &block : blocks) {
        if (block.isVertical()) {
            vertical.append(block);
        } else if (strongHorizontal(block)) {
            horizontal.append(block);
        } else {
            square.append(block);
        }
    }

    // Square-ish boxes follow the page direction instead of forming a group of
    // their own; a single wide sound-effect box must not flip the whole page.
    if (direction == Direction::Vertical) {
        const QVector<Block> dominant = vertical + square;
        if (horizontal.isEmpty()) {
            return sortVertical(dominant);
        }
        return sortVertical(dominant) + sortHorizontal(horizontal);
    }

    const QVector<Block> dominant = horizontal + square;
    if (vertical.isEmpty()) {
        return sortHorizontal(dominant);
    }
    return sortHorizontal(dominant) + sortVertical(vertical);
}

void dedupeBlocks(QVector<Block> *blocks)
{
    if (blocks == nullptr || blocks->size() <= 1) {
        return;
    }

    QVector<Block> kept;
    kept.reserve(blocks->size());
    for (const Block &block : *blocks) {
        bool duplicate = false;
        for (Block &existing : kept) {
            const QRectF existingBounds = existing.bounds();
            const QRectF blockBounds = block.bounds();
            if (intersectionOverUnion(existingBounds, blockBounds) >= 0.6) {
                if (block.score > existing.score + 0.05) {
                    existing = block;
                }
                duplicate = true;
                break;
            }
            const QString existingText = withoutSpaces(existing.text);
            if (!existingText.isEmpty() && existingText == withoutSpaces(block.text) && existingBounds.intersects(blockBounds)) {
                if (block.score > existing.score) {
                    existing = block;
                }
                duplicate = true;
                break;
            }
        }
        if (!duplicate) {
            kept.append(block);
        }
    }
    *blocks = kept;
}

} // namespace Ocr

#ifndef WEBTOON_EDIT_HISTORY_H
#define WEBTOON_EDIT_HISTORY_H

#include "webtoon_state.h"

#include <QPoint>
#include <QString>
#include <QStringList>
#include <QVector>

namespace Webtoon {

// Everything one gesture can change: the reader's lines and dropped ranges, the
// hand joins, the seam overrides and the orientation of the pages.
struct UserLayerSnapshot {
    UserMarks marks;
    QVector<QPoint> manualJoins;
    QVector<qint8> seamOverrides;
    QVector<TransformMark> rotations;
};

inline bool operator==(const UserLayerSnapshot &left, const UserLayerSnapshot &right)
{
    return left.marks == right.marks && left.manualJoins == right.manualJoins &&
            left.seamOverrides == right.seamOverrides && left.rotations == right.rotations;
}

inline bool operator!=(const UserLayerSnapshot &left, const UserLayerSnapshot &right)
{
    return !(left == right);
}

// The undo history of one surface, in memory only. The first step is the state
// the surface was opened with; every later step is one reader gesture. A step
// that changes nothing is not recorded, an edit after an undo drops what was
// undone, and the oldest step falls off the limit. Browsing keeps one for the
// book and the manual cut one for the session.
class WebtoonEditHistory
{
public:
    static constexpr int Limit = 100;

    // Starts again from the state a book was opened with. The first step has no
    // name: it is where "undo" goes back to, not a gesture.
    void reset(const UserLayerSnapshot &state);
    // Appends one gesture. False when the state did not change or when the
    // layer has not been reset yet.
    bool record(const QString &name, const UserLayerSnapshot &state);

    bool canUndo() const { return index > 0; }
    bool canRedo() const { return index >= 0 && index + 1 < steps.size(); }
    bool undo();
    bool redo();
    // Moves to `step`, the index `names()` uses. False when out of range.
    bool jumpTo(int step);

    int count() const { return int(steps.size()); }
    int currentIndex() const { return index; }
    QString nameAt(int step) const;
    QStringList names() const;
    const UserLayerSnapshot &current() const;
    const UserLayerSnapshot &stateAt(int step) const;

private:
    struct Step {
        UserLayerSnapshot state;
        QString name;
    };

    QVector<Step> steps;
    int index = -1;
};

} // namespace Webtoon

#endif // WEBTOON_EDIT_HISTORY_H

#include "webtoon_edit_history.h"

namespace Webtoon {

void WebtoonEditHistory::reset(const UserLayerSnapshot &state)
{
    steps.clear();
    steps.append(Step { state, QString() });
    index = 0;
}

bool WebtoonEditHistory::record(const QString &name, const UserLayerSnapshot &state)
{
    if (index < 0) {
        reset(state);
        return false;
    }
    if (state == steps.at(index).state) {
        return false;
    }

    // The steps after an undo describe a future the reader just left.
    while (steps.size() > index + 1) {
        steps.removeLast();
    }
    steps.append(Step { state, name });
    index = int(steps.size()) - 1;
    while (steps.size() > Limit) {
        steps.removeFirst();
        --index;
    }
    return true;
}

bool WebtoonEditHistory::undo()
{
    if (!canUndo()) {
        return false;
    }
    --index;
    return true;
}

bool WebtoonEditHistory::redo()
{
    if (!canRedo()) {
        return false;
    }
    ++index;
    return true;
}

bool WebtoonEditHistory::jumpTo(int step)
{
    if (step < 0 || step >= steps.size() || step == index) {
        return false;
    }
    index = step;
    return true;
}

QString WebtoonEditHistory::nameAt(int step) const
{
    if (step < 0 || step >= steps.size()) {
        return QString();
    }
    return steps.at(step).name;
}

QStringList WebtoonEditHistory::names() const
{
    QStringList names;
    names.reserve(steps.size());
    for (const Step &step : steps) {
        names.append(step.name);
    }
    return names;
}

const UserLayerSnapshot &WebtoonEditHistory::current() const
{
    static const UserLayerSnapshot empty;
    if (index < 0 || index >= steps.size()) {
        return empty;
    }
    return steps.at(index).state;
}

const UserLayerSnapshot &WebtoonEditHistory::stateAt(int step) const
{
    static const UserLayerSnapshot empty;
    if (step < 0 || step >= steps.size()) {
        return empty;
    }
    return steps.at(step).state;
}

} // namespace Webtoon

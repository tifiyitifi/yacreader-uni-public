#include "page_edit_plan_history.h"

namespace YACReader {
namespace PageEdit {

void PlanHistory::reset(const PlanSnapshot &opened)
{
    steps = { PlanStep { opened, PlanEditKind::Open, -1, Range(), 0 } };
    current = 0;
}

bool PlanHistory::record(PlanEditKind kind, const PlanSnapshot &after, int page, Range range, int count)
{
    if (steps.isEmpty()) {
        // No book has been opened into the history: the state is the plan it
        // starts from, and there is nothing to walk back to yet.
        reset(after);
        return false;
    }
    if (steps.at(current).state == after) {
        return false;
    }
    // An edit made after walking back replaces the steps that were walked back
    // over, as a history panel does: the future of a plan that has changed is
    // no longer a future.
    while (steps.size() > current + 1) {
        steps.removeLast();
    }
    steps.append(PlanStep { after, kind, page, range, count });
    current = steps.size() - 1;
    if (steps.size() > Limit) {
        dropOldestSteps(steps.size() - Limit);
    }
    return true;
}

std::optional<PlanSnapshot> PlanHistory::undo()
{
    if (!canUndo()) {
        return std::nullopt;
    }
    --current;
    return steps.at(current).state;
}

std::optional<PlanSnapshot> PlanHistory::redo()
{
    if (!canRedo()) {
        return std::nullopt;
    }
    ++current;
    return steps.at(current).state;
}

std::optional<PlanSnapshot> PlanHistory::jumpTo(int index)
{
    if (!isValidIndex(index) || index == current) {
        return std::nullopt;
    }
    current = index;
    return steps.at(current).state;
}

void PlanHistory::dropOldestSteps(int count)
{
    if (count <= 0 || steps.isEmpty()) {
        return;
    }
    count = qMin(count, steps.size());
    steps.erase(steps.begin(), steps.begin() + count);
    current = qMax(0, current - count);
}

} // namespace PageEdit
} // namespace YACReader

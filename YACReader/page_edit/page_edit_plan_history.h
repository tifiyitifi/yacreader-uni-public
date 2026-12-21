#ifndef YACREADER_PAGE_EDIT_PLAN_HISTORY_H
#define YACREADER_PAGE_EDIT_PLAN_HISTORY_H

#include "page_edit_segments.h"

#include <QList>
#include <QSet>

#include <optional>

namespace YACReader {
namespace PageEdit {

// What changed the plan, so the window can name the step in the history list.
// The enum carries no text: the list is built by the window, which translates.
enum class PlanEditKind {
    Open = 0, // the plan the book was opened with
    SetIn,
    SetOut,
    MarkPage,
    UnmarkPage,
    UnmarkRun,
    RemoveRange,
    // Several rows removed by one batch action. The step is one edit, so one
    // undo brings the whole group back.
    RemoveSegments,
    SplitRange,
    ClearAll,
};

// One state of the plan: the ranges to keep and the pages marked for removal.
// The undo history stores this whole pair, not a list of inverse operations.
struct PlanSnapshot {
    QList<Range> ranges;
    QSet<int> removed;

    bool operator==(const PlanSnapshot &other) const
    {
        return ranges == other.ranges && removed == other.removed;
    }
};

struct PlanStep {
    // The plan after this step.
    PlanSnapshot state;
    PlanEditKind kind = PlanEditKind::Open;
    // The page the edit named: an in/out point, a marked page, a split point.
    int page = -1;
    // The range the edit named: the run that was unmarked, the range removed.
    Range range;
    // How many rows a batch edit removed, so the history can say "3 segments".
    // In memory only: the undo state is the snapshot, not this number.
    int count = 0;
};

// The plan's undo history, in the shape of a Photoshop history panel: one step
// per edit, each holding the whole plan after it, with the current step in the
// middle of the list once the reader walks back. Editing after walking back
// truncates the steps after the current one.
//
// A snapshot pair is small (a plan is a handful of ranges and the marked pages)
// and it cannot drift the way a hand-written inverse operation can: an edit that
// is later given more to do still restores exactly what was there.
class PlanHistory
{
public:
    // LosslessCut keeps 100 states for its cut segments, and so does this.
    static constexpr int Limit = 100;

    // Starts a new history on the plan of the book just opened.
    void reset(const PlanSnapshot &opened);

    // Records a successful edit. The state after it is the whole plan, and the
    // same state as the current one is ignored (an edit that changed nothing
    // does not make a step). Editing after an undo drops the steps that were
    // walked back over.
    bool record(PlanEditKind kind, const PlanSnapshot &after, int page = -1, Range range = { }, int count = 0);

    bool canUndo() const { return current > 0; }
    bool canRedo() const { return current >= 0 && current + 1 < steps.size(); }
    int currentIndex() const { return current; }
    int count() const { return steps.size(); }
    const PlanStep &step(int index) const { return steps.at(index); }
    bool isValidIndex(int index) const { return index >= 0 && index < steps.size(); }

    // The state to apply: the previous step, the next one, or any step at all.
    // Empty when there is nowhere to go.
    std::optional<PlanSnapshot> undo();
    std::optional<PlanSnapshot> redo();
    std::optional<PlanSnapshot> jumpTo(int index);

private:
    void dropOldestSteps(int count);

    QList<PlanStep> steps;
    int current = 0;
};

} // namespace PageEdit
} // namespace YACReader

#endif // YACREADER_PAGE_EDIT_PLAN_HISTORY_H

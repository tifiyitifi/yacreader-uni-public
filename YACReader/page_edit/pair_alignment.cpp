#include "pair_alignment.h"

#include <algorithm>

namespace YACReader {
namespace PageEdit {
namespace {

// How far a page may have moved before the alignment gives up on the pair and
// treats the rest as two separate runs. A save never reorders pages; this only
// covers a copy that was edited by hand.
constexpr int kLookahead = 32;

} // namespace

PairAlignment PairAlignment::align(const QStringList &leftNames, const QStringList &rightNames)
{
    PairAlignment alignment;
    alignment.leftCount = leftNames.size();
    alignment.rightCount = rightNames.size();

    int left = 0;
    int right = 0;

    const auto flushRuns = [&alignment] {
        // Counted after the walk: a run is what a stretch of one-sided steps
        // amounts to, and every step of it reports the whole run so the page on
        // screen can say "this is page 2 of the 3 the copy does not have".
        int index = 0;
        while (index < alignment.steps.size()) {
            const bool missing = alignment.steps.at(index).left >= 0 && alignment.steps.at(index).right < 0;
            const bool extra = alignment.steps.at(index).left < 0 && alignment.steps.at(index).right >= 0;
            if (!missing && !extra) {
                ++index;
                continue;
            }
            int end = index;
            while (end + 1 < alignment.steps.size()) {
                const PairStep &next = alignment.steps.at(end + 1);
                if (missing && !(next.left >= 0 && next.right < 0)) {
                    break;
                }
                if (extra && !(next.left < 0 && next.right >= 0)) {
                    break;
                }
                ++end;
            }
            const int count = end - index + 1;
            const int first = missing ? alignment.steps.at(index).left : alignment.steps.at(index).right;
            const int last = missing ? alignment.steps.at(end).left : alignment.steps.at(end).right;
            for (int step = index; step <= end; ++step) {
                PairStep &value = alignment.steps[step];
                if (missing) {
                    value.missingCount = count;
                    value.missingFirst = first;
                    value.missingLast = last;
                } else {
                    value.extraCount = count;
                    value.extraFirst = first;
                    value.extraLast = last;
                }
            }
            index = end + 1;
        }
    };

    while (left < leftNames.size() && right < rightNames.size()) {
        if (leftNames.at(left) == rightNames.at(right)) {
            PairStep step;
            step.left = left;
            step.right = right;
            alignment.steps.append(step);
            ++alignment.paired;
            ++left;
            ++right;
            continue;
        }

        // The original page may be a little further down the copy (the pages
        // before it are missing), or the copy may have a page the original does
        // not (the pages before it are extra).
        int missing = -1;
        for (int ahead = 1; ahead <= kLookahead && left + ahead < leftNames.size(); ++ahead) {
            if (leftNames.at(left + ahead) == rightNames.at(right)) {
                missing = ahead;
                break;
            }
        }
        int extra = -1;
        for (int ahead = 1; ahead <= kLookahead && right + ahead < rightNames.size(); ++ahead) {
            if (leftNames.at(left) == rightNames.at(right + ahead)) {
                extra = ahead;
                break;
            }
        }

        // A save leaves pages out; it never adds them. A tie therefore reads as a
        // missing run, which is the shape the reader expects to see.
        if (missing >= 0 && (extra < 0 || missing <= extra)) {
            for (int step = 0; step < missing; ++step) {
                PairStep value;
                value.left = left + step;
                alignment.steps.append(value);
            }
            left += missing;
        } else if (extra >= 0) {
            for (int step = 0; step < extra; ++step) {
                PairStep value;
                value.right = right + step;
                alignment.steps.append(value);
            }
            right += extra;
        } else {
            PairStep value;
            value.left = left;
            alignment.steps.append(value);
            ++left;
        }
    }

    while (left < leftNames.size()) {
        PairStep value;
        value.left = left++;
        alignment.steps.append(value);
    }
    while (right < rightNames.size()) {
        PairStep value;
        value.right = right++;
        alignment.steps.append(value);
    }

    flushRuns();
    alignment.index();
    return alignment;
}

int PairAlignment::matchedPercent() const
{
    if (leftCount == 0) {
        return 0;
    }
    return (paired * 100) / leftCount;
}

void PairAlignment::index()
{
    for (int step = 0; step < steps.size(); ++step) {
        if (steps.at(step).left >= 0) {
            leftSteps.insert(steps.at(step).left, step);
        }
        if (steps.at(step).right >= 0) {
            rightSteps.insert(steps.at(step).right, step);
        }
    }
}

} // namespace PageEdit
} // namespace YACReader

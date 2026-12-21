#ifndef YACREADER_PAGE_EDIT_PAIR_ALIGNMENT_H
#define YACREADER_PAGE_EDIT_PAIR_ALIGNMENT_H

#include "page_edit_segments.h"

#include <QHash>
#include <QStringList>
#include <QVector>

namespace YACReader {
namespace PageEdit {

// One step of the synchronized walk through two files that come from the same
// book. A step always names the page of the source when it has one; the side that
// has nothing to show is -1, and the run it belongs to says how many pages the
// other file is missing there.
struct PairStep {
    // Page in the left file (the original), -1 for a page only the copy has.
    int left = -1;
    // Page in the right file (the copy), -1 when the original page has no copy.
    int right = -1;
    // The run of original pages the copy does not have, when this step is inside
    // one: 0 for a complete pair. Every step of the run carries the same count and
    // range, so the placeholder can say "3 pages missing here" on each of them.
    int missingCount = 0;
    int missingFirst = -1;
    int missingLast = -1;
    // The same for pages the copy has and the original does not, which a save
    // never produces and a merged or edited copy can.
    int extraCount = 0;
    int extraFirst = -1;
    int extraLast = -1;
};

// The page-for-page walk of two files of the same book.
//
// The writer keeps the archive entry name of every page it copies, so the pages of
// a saved copy are a subsequence of the pages of the original, in the same order.
// This aligns the two lists by that name, and resynchronises within a bounded
// window when a page was renamed or moved, instead of losing the rest of the
// walk. Two unrelated comics still answer: almost nothing pairs, and the window
// says so.
class PairAlignment
{
public:
    static PairAlignment align(const QStringList &leftNames, const QStringList &rightNames);

    int stepCount() const { return steps.size(); }
    bool isEmpty() const { return steps.isEmpty(); }
    const PairStep &step(int index) const { return steps.at(index); }

    // The step that shows the page, or -1 when the file does not have it.
    int stepForLeftPage(int page) const { return leftSteps.value(page, -1); }
    int stepForRightPage(int page) const { return rightSteps.value(page, -1); }

    // Steps that show a page of each file.
    int pairedSteps() const { return paired; }
    int leftPages() const { return leftCount; }
    int rightPages() const { return rightCount; }
    // How many pages of the original found their page in the copy, 0..100.
    int matchedPercent() const;

private:
    void index();

    QVector<PairStep> steps;
    QHash<int, int> leftSteps;
    QHash<int, int> rightSteps;
    int paired = 0;
    int leftCount = 0;
    int rightCount = 0;
};

} // namespace PageEdit
} // namespace YACReader

#endif // YACREADER_PAGE_EDIT_PAIR_ALIGNMENT_H

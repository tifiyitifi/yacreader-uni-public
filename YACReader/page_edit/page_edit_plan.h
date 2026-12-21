#ifndef YACREADER_PAGE_EDIT_PLAN_H
#define YACREADER_PAGE_EDIT_PLAN_H

#include "page_edit_segments.h"

#include <QList>
#include <QSet>
#include <QString>
#include <QStringList>
#include <QVector>

namespace YACReader {
namespace PageEdit {

// What the reader does with the two kinds of mark. The same three rules drive
// the save dialog and the preview view, so the two can never disagree.
enum class CutRule {
    // Keep the in/out ranges, ignore the pages marked for removal.
    KeepRanges = 0,
    // Keep the in/out ranges and drop the pages marked for removal inside them.
    KeepRangesMinusRemoved = 1,
    // Keep the whole book except the pages marked for removal.
    RemoveOnly = 2,
};

struct Selection {
    // Source pages the rule keeps, sorted. Empty when the rule has nothing to
    // keep; `valid` says whether the plan can be used at all.
    QList<int> keep;
    // Source pages the rule drops, sorted. They are what the dialog shows.
    QList<int> drop;
    // `visible[page]` is true for a kept page; sized to `totalPages`.
    QVector<bool> visible;

    QStringList warnings;
    bool valid = false;
    // The rule would write every page back, so there is nothing to save.
    bool noOp = false;
    QString error;
    int totalPages = 0;
};

// What a page overlay draws. A page can be inside an in/out range and marked
// for removal at the same time; the overlay shows both.
struct PageOverlayState {
    bool inRange = false;
    bool removed = false;
    bool inPoint = false;
    bool outPoint = false;

    bool operator==(const PageOverlayState &) const = default;
};

// One row of cut mode's segment list: an in/out range to keep, or a run of
// consecutive pages marked for removal. The two kinds share one list because
// the reader reads the plan as one table; `removal` tells them apart.
struct CutSegment {
    Range range;
    bool removal = false;
};

// The runs of consecutive pages in `pages` (sorted, as Marks returns them):
// 7, 8, 9 become one range 7..9.
QList<Range> pageRuns(const QList<int> &pages);

// The in/out ranges and the removal marks as one list, sorted by the first page
// (an in/out range comes before a removal run that starts on the same page).
// The list is what the segment panel shows and what the segment keys walk; the
// save still reads the plan itself, not this view.
QList<CutSegment> buildCutSegments(const QList<Range> &ranges, const QList<int> &removedPages);

// Builds the page list a rule selects. Open ranges are ignored (they have no
// out point yet) and reported in `warnings`; ranges are merged and clamped to
// the book.
Selection buildSelection(const Segments &segments, const QSet<int> &removed, const QString &path,
                         int totalPages, CutRule rule);

// A rule can only be chosen when the marks it needs exist. `hasRanges` means at
// least one closed range; `hasRemoved` means at least one page is marked.
bool ruleAvailable(CutRule rule, bool hasRanges, bool hasRemoved);

} // namespace PageEdit
} // namespace YACReader

#endif // YACREADER_PAGE_EDIT_PLAN_H

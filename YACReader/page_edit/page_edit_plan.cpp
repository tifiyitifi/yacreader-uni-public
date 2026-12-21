#include "page_edit_plan.h"

#include <QCoreApplication>

#include <algorithm>
#include <utility>

namespace YACReader {
namespace PageEdit {
namespace {

// lupdate only sees literals, so the texts live here as QT_TRANSLATE_NOOP
// constants and are translated at use time.
constexpr const char *kOpenRangeWarning = QT_TRANSLATE_NOOP("PageEdit", "The range starting on page %1 has no out point and is ignored.");
constexpr const char *kNoPage = QT_TRANSLATE_NOOP("PageEdit", "the book has no page");
constexpr const char *kNoClosedRange = QT_TRANSLATE_NOOP("PageEdit", "no closed in/out range");
constexpr const char *kNoRemoval = QT_TRANSLATE_NOOP("PageEdit", "no page is marked for removal");
constexpr const char *kRemovalInsideRange = QT_TRANSLATE_NOOP("PageEdit", "Pages marked for removal inside an in/out range are ignored by this rule.");
constexpr const char *kEveryPageDropped = QT_TRANSLATE_NOOP("PageEdit", "every page is dropped");

QString planText(const char *text)
{
    return QCoreApplication::translate("PageEdit", text);
}

// Overlapping and adjacent ranges are one range for every purpose the reader
// shows: the rail paints one band, the dialog counts one run, the writer keeps
// one block of pages.
QList<Range> mergedRanges(const QList<Range> &ranges)
{
    QList<Range> closed;
    for (const Range &range : ranges) {
        if (range.closed()) {
            closed.append(range);
        }
    }

    std::sort(closed.begin(), closed.end(), [](const Range &a, const Range &b) {
        return a.first < b.first;
    });

    QList<Range> merged;
    for (const Range &range : closed) {
        if (!merged.isEmpty() && range.first <= merged.last().last + 1) {
            merged.last().last = std::max(merged.last().last, range.last);
        } else {
            merged.append(range);
        }
    }
    return merged;
}

QString openRangeWarning(const QList<Range> &allRanges)
{
    QStringList starts;
    for (const Range &range : allRanges) {
        if (!range.closed()) {
            starts << QString::number(range.first + 1);
        }
    }
    if (starts.isEmpty()) {
        return QString();
    }
    return planText(kOpenRangeWarning)
            .arg(starts.join(QStringLiteral(", ")));
}

} // namespace

QList<Range> pageRuns(const QList<int> &pages)
{
    QList<int> sorted = pages;
    std::sort(sorted.begin(), sorted.end());
    sorted.erase(std::unique(sorted.begin(), sorted.end()), sorted.end());

    QList<Range> runs;
    for (const int page : std::as_const(sorted)) {
        if (page < 0) {
            continue;
        }
        if (!runs.isEmpty() && page == runs.last().last + 1) {
            runs.last().last = page;
        } else {
            runs.append(Range { page, page });
        }
    }
    return runs;
}

QList<CutSegment> buildCutSegments(const QList<Range> &ranges, const QList<int> &removedPages)
{
    QList<CutSegment> rows;
    rows.reserve(ranges.size() + removedPages.size());
    for (const Range &range : ranges) {
        if (range.first < 0) {
            continue;
        }
        rows.append(CutSegment { range, false });
    }
    for (const Range &run : pageRuns(removedPages)) {
        rows.append(CutSegment { run, true });
    }
    // One table in reading order. A page that is both kept and marked for
    // removal is two rows at the same start; the range comes first because it
    // is the larger decision.
    std::stable_sort(rows.begin(), rows.end(), [](const CutSegment &a, const CutSegment &b) {
        if (a.range.first != b.range.first) {
            return a.range.first < b.range.first;
        }
        return !a.removal && b.removal;
    });
    return rows;
}

bool ruleAvailable(CutRule rule, bool hasRanges, bool hasRemoved)
{
    switch (rule) {
    case CutRule::KeepRanges:
        return hasRanges;
    case CutRule::KeepRangesMinusRemoved:
        return hasRanges;
    case CutRule::RemoveOnly:
        return hasRemoved;
    }
    return false;
}

Selection buildSelection(const Segments &segments, const QSet<int> &removed, const QString &path,
                         int totalPages, CutRule rule)
{
    Selection selection;
    selection.totalPages = std::max(0, totalPages);
    selection.visible = QVector<bool>(selection.totalPages, false);

    if (selection.totalPages <= 0) {
        selection.error = planText(kNoPage);
        return selection;
    }

    const QList<Range> allRanges = segments.ranges(path);
    const QString openWarning = openRangeWarning(allRanges);
    if (!openWarning.isEmpty()) {
        selection.warnings << openWarning;
    }

    const bool hasRanges = !mergedRanges(allRanges).isEmpty();
    const bool hasRemoved = !removed.isEmpty();
    if (!ruleAvailable(rule, hasRanges, hasRemoved)) {
        switch (rule) {
        case CutRule::KeepRanges:
        case CutRule::KeepRangesMinusRemoved:
            selection.error = planText(kNoClosedRange);
            break;
        case CutRule::RemoveOnly:
            selection.error = planText(kNoRemoval);
            break;
        }
        return selection;
    }

    QList<int> keep;
    if (rule == CutRule::RemoveOnly) {
        for (int page = 0; page < selection.totalPages; ++page) {
            if (!removed.contains(page)) {
                keep.append(page);
            }
        }
    } else {
        const QList<Range> merged = mergedRanges(allRanges);
        bool removedInsideRanges = false;
        for (const Range &range : merged) {
            const int first = std::max(0, range.first);
            const int last = std::min(selection.totalPages - 1, range.last);
            for (int page = first; page <= last; ++page) {
                if (removed.contains(page)) {
                    removedInsideRanges = true;
                    if (rule == CutRule::KeepRangesMinusRemoved) {
                        continue;
                    }
                }
                keep.append(page);
            }
        }
        if (rule == CutRule::KeepRanges && removedInsideRanges) {
            selection.warnings << planText(kRemovalInsideRange);
        }
    }

    std::sort(keep.begin(), keep.end());
    keep.erase(std::unique(keep.begin(), keep.end()), keep.end());
    for (const int page : keep) {
        if (page >= 0 && page < selection.totalPages) {
            selection.visible[page] = true;
        }
    }

    for (int page = 0; page < selection.totalPages; ++page) {
        if (!selection.visible.at(page)) {
            selection.drop.append(page);
        }
    }

    if (keep.isEmpty()) {
        selection.error = planText(kEveryPageDropped);
        return selection;
    }

    selection.keep = keep;
    selection.noOp = keep.size() == selection.totalPages;
    selection.valid = true;
    return selection;
}

} // namespace PageEdit
} // namespace YACReader

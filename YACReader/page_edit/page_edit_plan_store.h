#ifndef YACREADER_PAGE_EDIT_PLAN_STORE_H
#define YACREADER_PAGE_EDIT_PLAN_STORE_H

#include "page_edit_segments.h"

#include <QList>
#include <QSet>
#include <QString>

namespace YACReader {
namespace PageEdit {

// One copy that a save produced, kept with the plan so the reader can offer the
// copies of this book for comparison long after the save.
struct SavedCopy {
    QString path;
    // The CutRule that produced the copy, so two saves of the same book with
    // different rules can be told apart in the list.
    int rule = 1;
    int keptPages = 0;
    int sourcePages = 0;
    // Seconds since the epoch.
    qint64 savedAt = 0;
};

// Where a plan belongs. A comic of a library is stored in that library's database,
// keyed by its comic_info row: the marks belong to the content, so replacing the
// file keeps them. `comicInfoId` is zero for a comic opened on its own, and the
// plan then lives in the reader's settings folder, the way it always did.
struct PlanKey {
    QString comicPath;
    QString libraryRoot;
    qint64 comicInfoId = 0;

    bool usesDatabase() const { return !libraryRoot.isEmpty() && comicInfoId > 0; }
};

// The cut plan of one book as it is written to disk: the in/out ranges, the pages
// marked for removal, the rule the reader used last, and the copies the plan has
// produced.
struct StoredPlan {
    QList<Range> ranges;
    QSet<int> removed;
    int lastRule = 1;
    QList<SavedCopy> copies;
    // True when there are marks to apply; a record with only copies is valid as a
    // record and empty as a plan.
    bool valid = false;
};

// The cut plans, in the database of the library the comic belongs to, and in a
// JSON file next to the reader's settings for a comic opened on its own.
//
// The database is the place of record: a plan written while the database was
// locked (or before the table existed) leaves its JSON behind, and the next load
// moves it in. A plan is never keyed by the size or the date of the file, so
// replacing a comic does not lose the marks; it is removed when the comic itself
// is: the rows go with the comic_info, and the JSON files of files that no longer
// exist are pruned at start-up.
class PlanStore
{
public:
    static bool load(const PlanKey &key, StoredPlan *plan);
    // Writes the marks and the rule. The copies of the record are untouched.
    static bool save(const PlanKey &key, const StoredPlan &plan);
    // Drops the marks but keeps the copies, so the reader can still compare with
    // what was saved from this book.
    static void clearMarks(const PlanKey &key);
    // Drops everything the store knows about the book.
    static void forget(const PlanKey &key);

    // The copies saved from this book, newest first. Rows whose file is gone are
    // removed on the way out.
    static QList<SavedCopy> copies(const PlanKey &key);
    static bool addCopy(const PlanKey &key, const SavedCopy &copy);

    // Removes the plans of comics whose file is no longer there. The database
    // rows follow the comic_info; this is the cleanup of the file fallback.
    static void pruneMissing();

    static QString directory();
    static QString keyFor(const QString &comicPath);

    // Tests write into a temporary directory instead of the real profile.
    static void setDirectoryForTesting(const QString &directory);
    static void clearDirectoryOverride();
};

} // namespace PageEdit
} // namespace YACReader

#endif // YACREADER_PAGE_EDIT_PLAN_STORE_H

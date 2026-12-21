#ifndef UNIFIED_LIBRARY_SESSION_H
#define UNIFIED_LIBRARY_SESSION_H

#include "unified_library_order.h"
#include "unified_library_pager.h"
#include "unified_library_search.h"
#include "unified_library_sources.h"

#include <QElapsedTimer>
#include <QFutureWatcher>
#include <QList>
#include <QObject>
#include <QStringList>

#include <atomic>

namespace UnifiedLibrary {

// Everything the unified browser needs to show a page: the libraries, the global order and
// the page on screen.
//
// The order costs one full scan per library, so it is built in a worker thread and the
// first screen waits for it. The order stays valid while it is rebuilt, so a rebuild does
// not empty the view; it re-anchors on the row that was at the top instead.
class Session : public QObject
{
    Q_OBJECT
public:
    explicit Session(int pageSize = Pager::DefaultPageSize, QObject *parent = nullptr);
    ~Session() override;

    // Replaces the library list. The order is dropped when the list changed, because row
    // identities are indices into it; call build() afterwards.
    void setLibraries(const QList<LibraryRef> &libraries);
    QList<LibraryRef> libraries() const { return refs; }

    // Starts a build. False when one is already running: use rebuild() for that case.
    bool build();
    // Rebuilds now, or as soon as the build in flight finishes.
    void rebuild();
    // Asks the build in flight to stop. The order already on screen is kept.
    void cancel();

    bool isBuilding() const { return building; }
    // Whether the build in flight has been asked to stop because the page it was building for
    // is not the one on screen any more. The pending build starts when it returns.
    bool isCancelling() const { return building && cancelled.load(); }
    bool hasOrder() const { return built; }
    // Whether the order on screen is the one the libraries have now: it was built, nothing
    // is being read, and no library was written since. A page with an old order may still
    // show its rows, but it is not an answer for the current files.
    bool isOrderCurrent() const;
    // Whether the order on screen is older than the libraries it was built from. A build
    // that is running is not asked again: rebuild() already queues one.
    bool needsRebuild() const;
    // Marks the order as out of date without dropping it: the page stays on screen while it
    // is built again. Called when the application itself wrote a library.
    void invalidateOrder();
    // Accepts the files as they are now, without reading them again. Only for a write the
    // caller knows cannot change a sort key (reading progress, the "opened" mark): a write
    // that did change one of them must go through invalidateOrder() or rebuild().
    void revalidateOrder();
    const Pager &pager() const { return page; }
    QStringList failedLibraries() const { return failed; }

    // The library the order is limited to, or nothing for every library. The filter is
    // applied to the order already built, so it costs no scan; it goes back to the first
    // page, because the rows that were on screen are not the same list any more.
    void setLibraryFilter(std::optional<quint32> libraryIndex);
    std::optional<quint32> libraryFilter() const { return filter; }

    // Narrow a Trash page to one restore directory and the directories under it. The rows
    // of the order carry the directory they will be restored into, so this costs no scan. An
    // empty directory clears the filter. It only affects a Trash order.
    void setTrashDirectoryFilter(const QString &directory);
    QString trashDirectoryFilter() const { return trashDirectory; }
    // Whether `row` belongs to the directory filter (every row does when there is none, or
    // when the row has no directory, which keeps an unknown row instead of hiding it).
    bool rowMatchesTrashDirectory(const RowRef &row) const;

    // Paging. Each returns whether the page on screen changed.
    bool setPage(int pageNumber) { return page.setPage(pageNumber); }
    bool firstPage() { return page.setPage(0); }
    bool lastPage() { return page.setPage(page.pageCount() - 1); }
    bool nextPage() { return page.next(); }
    bool previousPage() { return page.previous(); }

    // Changing the page size is a setting, so it can happen while a page is on screen
    bool setPageSize(int pageSize);
    int pageSize() const { return page.pageSize(); }

    // The comics of the page on screen, in the order of the list. Rows whose comic
    // disappeared are missing, so the result can be shorter than the page. Blocks on the
    // database for one query per library in the page, which is what a folder load does too.
    QList<ComicRow> currentPage() const;

    // Searches every library in a worker thread. Only the last search started is
    // delivered, so a slow one cannot overwrite the results of a newer one.
    void search(const QString &filter);
    void cancelSearch();

signals:
    void progress(int librariesDone, int librariesTotal);
    void finished(bool cancelled);
    void failedLibrariesChanged(QStringList libraries);
    void searchFinished(SearchResult result);

private:
    void startBuild();
    void onBuildFinished();
    void startSearch();
    void onSearchFinished();
    // rebuilds the order of the pager from `fullOrder` and the filter
    void applyFilter();

    QList<LibraryRef> refs;
    // the order every library was built into, before the filter; `page` holds the rows that
    // are on screen
    QList<RowRef> fullOrder;
    std::optional<quint32> filter;
    // The restore directory a Trash page is narrowed to; empty for every row. The directory
    // of each row comes from the order itself (see OrderBuilder::Result).
    QString trashDirectory;
    QList<QHash<qint64, QString>> trashDirectories;
    // the list the order being built belongs to, so a list that changes mid-build does not
    // leave rows pointing at the wrong library
    QList<LibraryRef> buildingFor;
    Pager page;
    QStringList failed;
    std::atomic_bool cancelled { false };
    bool building = false;
    bool pending = false;
    bool built = false;
    // Set when the order was invalidated while a build was running: that build may not have
    // read the write, so it must not stamp its result as current. Cleared when a build starts,
    // which reads the files as they are.
    bool orderInvalidated = false;
    // the libraries the order on screen was built from, so it is only built again when one
    // of them was written
    QStringList orderStamps;
    // set while a build is running, so the log says how long it took
    QElapsedTimer buildClock;
    QFutureWatcher<OrderBuilder::Result> *watcher = nullptr;

    // A search is a second, independent job: typing does not cancel a build and a build
    // does not drop a search.
    std::atomic_bool searchCancelled { false };
    bool searching = false;
    bool searchPending = false;
    QString requestedSearch;
    quint64 searchGeneration = 0;
    quint64 runningSearchGeneration = 0;
    QFutureWatcher<SearchResult> *searchWatcher = nullptr;
};

}

#endif // UNIFIED_LIBRARY_SESSION_H

#include "unified_library_session.h"

#include "unified_library_timing.h"

#include <QtConcurrent/QtConcurrentRun>

namespace UnifiedLibrary {

Session::Session(int pageSize, QObject *parent)
    : QObject(parent), page(pageSize)
{
}

Session::~Session()
{
    cancelled = true;
    pending = false;
    searchCancelled = true;
    searchPending = false;

    if (watcher != nullptr && watcher->isRunning())
        watcher->waitForFinished();
    if (searchWatcher != nullptr && searchWatcher->isRunning())
        searchWatcher->waitForFinished();
}

void Session::setLibraries(const QList<LibraryRef> &libraries)
{
    // The whole reference is compared, not a subset: a row is (index into this list,
    // comic id), and the reader protocol addresses a library by its legacy numeric id,
    // so a library that keeps its path and its name but renumbers itself is a different
    // entry. The name is part of it too, because the page title shows it. Comparing the
    // struct keeps this in step with LibraryRef::operator==; a field added there is not
    // silently ignored here.
    bool same = refs.size() == libraries.size();
    for (qsizetype index = 0; same && index < refs.size(); ++index) {
        same = refs.at(index) == libraries.at(index);
    }

    if (same)
        return;

    refs = libraries;

    // A row is (index into this list, comic id), so an order built for another list would
    // point at the wrong libraries.
    fullOrder.clear();
    filter.reset();
    trashDirectory.clear();
    trashDirectories.clear();
    page.setOrder({ });
    built = false;
    orderStamps.clear();
    // `failed` is not cleared here: the next build reports the new list, and until then the
    // hint belongs to the order that was thrown away anyway.

    // A search in flight was looking at the old list, and must not be taken for a result
    // of the new one. Its result would be dropped anyway, so stop the worker instead of
    // letting it read every library it no longer has a use for.
    ++searchGeneration;
    cancelSearch();
    requestedSearch.clear();
}

bool Session::build()
{
    if (building)
        return false;

    startBuild();
    return true;
}

void Session::rebuild()
{
    if (building) {
        // A build for another page is wasted work, and the page that is on screen waits for
        // it: opening the Trash queued behind the scan of every library that built the list
        // that was just left. Ask it to stop; onBuildFinished starts the pending build.
        if (buildingFor != refs)
            cancelled = true;
        pending = true;
        return;
    }

    startBuild();
}

void Session::cancel()
{
    pending = false;
    if (building)
        cancelled = true;
}

bool Session::needsRebuild() const
{
    if (!built)
        return true;

    // A build in flight already reads the libraries again.
    if (building)
        return false;

    return orderStamps != librariesStamp(refs);
}

bool Session::isOrderCurrent() const
{
    if (!built || building)
        return false;

    return orderStamps == librariesStamp(refs);
}

void Session::invalidateOrder()
{
    // An empty list of stamps never matches a real one, so the next check rebuilds even when
    // the files happen to look unchanged.
    orderStamps.clear();
    // A build that is running may have read the library before the write: its result is not
    // the current files, and onBuildFinished must not stamp it as if it were.
    if (building)
        orderInvalidated = true;
}

void Session::revalidateOrder()
{
    // A build in flight reads the libraries itself and records their stamps when it finishes;
    // an order that was never built has nothing to accept. An order that was invalidated
    // (its stamps are gone) is not accepted either: the write it was invalidated for may not
    // be in it, and only a build can tell.
    if (!built || building || orderStamps.isEmpty())
        return;

    // The caller just wrote a row the order does not sort on (see the header): the stamps are
    // taken as they are, so the next needsRebuild() does not rescan every library for it.
    // This also accepts any other change made to these files at the same moment, which costs
    // one order that stays in the old order until the next write. It cannot show a wrong row:
    // a row is (library, comic) and a page load already drops the ones that are gone.
    orderStamps = librariesStamp(refs);
}

bool Session::setPageSize(int pageSize)
{
    if (pageSize == page.pageSize())
        return false;

    page.setPageSize(pageSize);
    return true;
}

void Session::setLibraryFilter(std::optional<quint32> libraryIndex)
{
    if (filter == libraryIndex)
        return;

    filter = libraryIndex;

    // A filter set while the first order is being built is only remembered: the build
    // applies it when it finishes.
    if (!built)
        return;

    applyFilter();
    page.setPage(0);
}

void Session::setTrashDirectoryFilter(const QString &directory)
{
    if (trashDirectory == directory)
        return;

    trashDirectory = directory;

    // A filter set while the first order is being built is only remembered: the build
    // applies it when it finishes.
    if (!built)
        return;

    applyFilter();
    page.setPage(0);
}

bool Session::rowMatchesTrashDirectory(const RowRef &row) const
{
    if (trashDirectory.isEmpty())
        return true;

    if (row.libraryIndex >= static_cast<quint32>(trashDirectories.size()))
        return true;

    const auto &byComic = trashDirectories.at(row.libraryIndex);
    const auto directory = byComic.constFind(row.comicId);
    if (directory == byComic.cend())
        return true;

    // A folder row stands for its whole subtree, like the folder it names: a comic restored
    // into a subfolder belongs to it too.
    return *directory == trashDirectory || directory->startsWith(trashDirectory + QLatin1Char('/'));
}

void Session::applyFilter()
{
    if (!filter && trashDirectory.isEmpty()) {
        page.setOrder(fullOrder);
        return;
    }

    QList<RowRef> filtered;
    filtered.reserve(fullOrder.size());
    for (const auto &row : fullOrder) {
        if (filter && row.libraryIndex != *filter)
            continue;
        if (!rowMatchesTrashDirectory(row))
            continue;

        filtered.append(row);
    }

    page.setOrder(filtered);
}

void Session::search(const QString &filter)
{
    requestedSearch = filter;
    ++searchGeneration;

    if (searching) {
        // one search at a time: the running one finishes into a stale generation and the
        // last text typed starts right after it
        searchPending = true;
        return;
    }

    startSearch();
}

void Session::cancelSearch()
{
    searchPending = false;
    if (!searching)
        return;

    // A result the worker has already read is still on its way: the generation is what
    // drops it in onSearchFinished, so cancelling moves it like a new search does.
    ++searchGeneration;
    searchCancelled = true;
}

QList<ComicRow> Session::currentPage() const
{
    if (!built)
        return { };

    const Timing timing("load the rows of a page");
    return loadRows(refs, page.currentRows());
}

void Session::startBuild()
{
    building = true;
    cancelled = false;
    // This build reads the files now, so an invalidation that came before it is answered by
    // its result; only one that lands while it runs makes that result old.
    orderInvalidated = false;
    // how long the order takes to build, for the log
    if (timingEnabled())
        buildClock.start();
    // `failed` is kept until the build tells whether a library was fixed, so the title of
    // the page that is still on screen does not lose its hint in the meantime.
    buildingFor = refs;

    watcher = new QFutureWatcher<OrderBuilder::Result>(this);
    connect(watcher, &QFutureWatcher<OrderBuilder::Result>::finished, this, &Session::onBuildFinished);

    // The worker gets its own copy of the list: the GUI thread is free to replace `refs`
    // while the order is being built.
    const auto libraries = refs;
    watcher->setFuture(QtConcurrent::run([this, libraries] {
        return OrderBuilder::build(libraries, &cancelled, [this](int done, int total) {
            // Emit from this object's thread, so a receiver never gets a signal from the
            // worker thread.
            QMetaObject::invokeMethod(
                    this, [this, done, total] { emit progress(done, total); }, Qt::QueuedConnection);
        });
    }));
}

void Session::onBuildFinished()
{
    auto *finishedWatcher = watcher;
    watcher = nullptr;

    const auto result = finishedWatcher->result();
    finishedWatcher->deleteLater();

    building = false;

    if (buildClock.isValid()) {
        logTiming("build the order of every library", buildClock.elapsed());
        buildClock.invalidate();
    }

    const bool stale = buildingFor != refs;

    if (result.cancelled || stale) {
        // the last good order is still on screen, and a change of the library list has
        // already asked for the rebuild this one is in the way of
        emit finished(true);
    } else {
        fullOrder = result.rows;
        trashDirectories = result.trashDirectories;
        applyFilter();
        built = true;
        // The stamps are read after the build, so a write that landed during it is not lost:
        // an invalidation that arrived while this build ran leaves the order out of date
        // until the next build reads the files again. The rows stay on screen meanwhile.
        if (orderInvalidated) {
            orderStamps.clear();
            orderInvalidated = false;
        } else {
            orderStamps = librariesStamp(refs);
        }

        // Before `finished`, so a receiver that reacts to the page already knows which
        // libraries are missing. A build that fixes a library clears the hint the same way.
        if (result.failedLibraries != failed) {
            failed = result.failedLibraries;
            emit failedLibrariesChanged(failed);
        }

        emit finished(false);
    }

    // A rebuild asked for while this one was running, which is what a library change
    // during the first build looks like.
    if (pending) {
        pending = false;
        startBuild();
    }
}

void Session::startSearch()
{
    searching = true;
    searchPending = false;
    searchCancelled = false;
    runningSearchGeneration = searchGeneration;

    searchWatcher = new QFutureWatcher<SearchResult>(this);
    connect(searchWatcher, &QFutureWatcher<SearchResult>::finished, this, &Session::onSearchFinished);

    const auto libraries = refs;
    const auto filter = requestedSearch;
    searchWatcher->setFuture(QtConcurrent::run([this, libraries, filter] {
        return UnifiedLibrary::search(libraries, filter, &searchCancelled);
    }));
}

void Session::onSearchFinished()
{
    auto *finishedWatcher = searchWatcher;
    searchWatcher = nullptr;

    const auto result = finishedWatcher->result();
    finishedWatcher->deleteLater();

    searching = false;

    // A search that was replaced while it ran is dropped: it would put back results for
    // text the user has already changed.
    if (runningSearchGeneration == searchGeneration)
        emit searchFinished(result);

    if (searchPending)
        startSearch();
}

}

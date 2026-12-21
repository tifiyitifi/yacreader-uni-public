#include "unified_library_search.h"

#include "data_base_management.h"
#include "search_query.h"
#include "unified_library_sources.h"

#include <QSqlDatabase>
#include <QSqlQuery>
#include <QSqlRecord>

#include <algorithm>
#include <exception>
#include <optional>
#include <utility>
#include <vector>

namespace UnifiedLibrary {

namespace {

// One library, one query: exactly what the single-library search runs. Nothing when the
// library cannot be opened, so a broken library is reported instead of looking empty.
std::optional<QList<ComicDB>> searchLibrary(const LibraryRef &library, const QString &filter, bool &invalidFilter)
{
    QList<ComicDB> comics;
    bool readable = true;

    QString connectionName;
    {
        // A worker thread: waiting for a writer blocks no interface, and a library would
        // otherwise drop out of the results for a lock that lasts a moment.
        QSqlDatabase db = openLibraryDatabase(library, WorkerBusyTimeoutMs);
        if (!db.isOpen())
            return std::nullopt;

        connectionName = db.connectionName();
        try {
            // The search query is written against `comic` and `comic_info`. A temporary view
            // with the columns of a comic lets the same query read the comics waiting in
            // `trash`, without a second copy of the filter language.
            if (library.content == Content::Trash) {
                QSqlQuery view(db);
                if (!view.exec("CREATE TEMP VIEW comic AS "
                               "SELECT id, comicInfoId, originalFolderId AS parentId, originalName AS fileName, storedPath AS path "
                               "FROM trash_comic")) {
                    readable = false;
                }
            }

            if (readable) {
                auto query = comicsSearchQuery(db, filter);
                const auto indexes = ComicDB::columnIndexes(query.record(), "c", "ci");
                while (query.next()) {
                    auto comic = ComicDB::fromQuery(query, indexes);
                    // The search shows the same rows as the page: a comic whose file left
                    // `trash` by hand is not one of them.
                    if (library.content == Content::Trash && !trashComicExists(library, comic.file.path))
                        continue;
                    comics.append(std::move(comic));
                }
            }
        } catch (const std::exception &) {
            // an expression that does not parse yet; the user is still typing
            invalidFilter = true;
        }
        db.close();
    }
    QSqlDatabase::removeDatabase(connectionName);

    if (!readable)
        return std::nullopt;
    return comics;
}

}

SearchResult search(const QList<LibraryRef> &libraries, const QString &filter, const std::atomic_bool *cancelled)
{
    SearchResult result;

    struct Match {
        SortKey key;
        ComicDB comic;
    };
    QList<Match> matches;

    for (qsizetype index = 0; index < libraries.size(); ++index) {
        if (cancelled != nullptr && cancelled->load()) {
            result.cancelled = true;
            return result;
        }

        bool invalidFilter = false;
        auto comics = searchLibrary(libraries.at(index), filter, invalidFilter);

        if (!comics) {
            result.failedLibraries.append(libraries.at(index).name);
            continue;
        }

        if (invalidFilter) {
            result.invalidFilter = true;
            continue;
        }

        // A full page means the query stopped at its cap, so there are probably more.
        if (comics->size() >= SearchComicsLimit)
            result.saturated = true;

        const auto libraryIndex = static_cast<quint32>(index);
        for (const auto &comic : std::as_const(*comics))
            matches.append(Match { sortKeyOf(comic, libraryIndex), comic });
    }

    // Every library is already near the search order, but only a global sort of the union
    // gives the same sequence the unified list shows: series, volume, number, file name,
    // then the row identity.
    std::sort(matches.begin(), matches.end(), [](const Match &left, const Match &right) {
        return sortKeyLessThan(left.key, right.key);
    });

    result.rows.reserve(matches.size());
    for (auto &match : matches)
        result.rows.append(ComicRow { RowRef { match.key.libraryIndex, match.key.comicId }, std::move(match.comic) });

    return result;
}

}

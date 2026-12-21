#ifndef UNIFIED_LIBRARY_SEARCH_H
#define UNIFIED_LIBRARY_SEARCH_H

#include "unified_library_sources.h"

#include <QList>
#include <QMetaType>
#include <QString>
#include <QStringList>

#include <atomic>

namespace UnifiedLibrary {

struct SearchResult {
    // The matches, in the order of the unified list.
    QList<ComicRow> rows;
    QStringList failedLibraries;
    // The filter cannot be parsed, so nothing matched. Told apart from an empty result
    // because the user is still typing the expression.
    bool invalidFilter = false;
    // A library had more matches than a search returns, so its rows here are the first
    // ones in order, not all of them.
    bool saturated = false;
    bool cancelled = false;
};

// The comics of every library that match `filter`, in the order of the unified list.
// Each library runs the same query and the same cap as the single-library search, so a
// result never disagrees with what that search shows for the same library.
SearchResult search(const QList<LibraryRef> &libraries, const QString &filter,
                    const std::atomic_bool *cancelled = nullptr);

}

Q_DECLARE_METATYPE(UnifiedLibrary::SearchResult)

#endif // UNIFIED_LIBRARY_SEARCH_H

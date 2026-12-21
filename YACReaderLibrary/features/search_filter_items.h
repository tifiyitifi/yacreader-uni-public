#ifndef SEARCH_FILTER_ITEMS_H
#define SEARCH_FILTER_ITEMS_H

#include <QList>
#include <QString>

class QSettings;

// One of the quick filters offered under the library search field. `query` is the search text
// the filter applies; it depends on the settings for "Recently added", so the table is built
// on demand instead of being a constant list.
struct SearchFilterItem {
    QString label;
    QString query;
};

// The filters shared by the plain QMenu and by the search-history popup, so the two can never
// drift apart. The labels use the "LibraryWindow" translation context, like the menu always
// did.
QList<SearchFilterItem> searchFilterItems(QSettings *settings);

#endif

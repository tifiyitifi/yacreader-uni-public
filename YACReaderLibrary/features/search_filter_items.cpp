#include "search_filter_items.h"

#include "yacreader_global_gui.h"

#include <QCoreApplication>
#include <QSettings>

QList<SearchFilterItem> searchFilterItems(QSettings *settings)
{
    auto translate = [](const char *text) {
        return QCoreApplication::translate("LibraryWindow", text);
    };

    const int recentDays = settings != nullptr
            ? settings->value(NUM_DAYS_TO_CONSIDER_RECENT, 1).toInt()
            : 1;

    return {
        { translate("Unread"), QStringLiteral("read:false") },
        { translate("In progress"), QStringLiteral("hasBeenOpened:true AND read:false") },
        { translate("Highly rated"), QStringLiteral("rating>=4") },
        { translate("Recently added"), QStringLiteral("added>%1").arg(recentDays) },
    };
}

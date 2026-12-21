#include "search_filters_menu.h"

#include "search_filter_items.h"
#include "search_syntax_dialog.h"

#include <QCoreApplication>
#include <QMenu>
#include <QSettings>

QMenu *createSearchFiltersMenu(QWidget *parent, QSettings *settings, const std::function<void(const QString &)> &apply)
{
    auto *menu = new QMenu(QCoreApplication::translate("LibraryWindow", "Search filters"), parent);
    menu->setMinimumWidth(190);

    // The same table the search-history popup shows, so the two lists cannot drift apart.
    for (const auto &filter : searchFilterItems(settings)) {
        auto *action = menu->addAction(filter.label);
        const auto query = filter.query;
        QObject::connect(action, &QAction::triggered, menu, [apply, query] { apply(query); });
    }

    menu->addSeparator();
    auto *syntaxAction = menu->addAction(QCoreApplication::translate("LibraryWindow", "Search syntax…"));
    QObject::connect(syntaxAction, &QAction::triggered, menu, [parent] {
        auto *dialog = new SearchSyntaxDialog(parent);
        dialog->setAttribute(Qt::WA_DeleteOnClose);
        dialog->open();
    });

    return menu;
}

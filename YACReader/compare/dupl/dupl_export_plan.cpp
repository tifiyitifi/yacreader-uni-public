#include "dupl_export_plan.h"

#include "dupl_session_store.h"

#include <QHash>

namespace YACReader {
namespace Compare {
namespace Dupl {

namespace {

struct RuntimeExportPlan {
    QString pathA;
    QString pathB;
    QSet<PageRef> deleted;
    QSet<PageRef> saved;
    QVector<PageRef> order;
    QStringList exportedFiles;
};

QHash<QString, RuntimeExportPlan> &plans()
{
    static QHash<QString, RuntimeExportPlan> store;
    return store;
}

QString planKey(const QString &pathA, const QString &pathB)
{
    const QString first = sessionBookKey(pathA);
    const QString second = sessionBookKey(pathB);
    return first < second ? first + QLatin1Char('-') + second : second + QLatin1Char('-') + first;
}

PageRef turnedPage(const PageRef &page)
{
    return { page.book == Book::A ? Book::B : Book::A, page.page };
}

} // namespace

void saveRuntimeExportPlan(const Session &session)
{
    if (!session.hasBooks())
        return;

    RuntimeExportPlan plan;
    plan.pathA = session.bookPath(Book::A);
    plan.pathB = session.bookPath(Book::B);
    plan.deleted = session.deleted();
    plan.saved = session.saved();
    plan.order = session.exportOrder();
    plan.exportedFiles = session.exportedFiles();
    plans().insert(planKey(plan.pathA, plan.pathB), plan);
}

void applyRuntimeExportPlan(Session &session)
{
    session.setDeletedPages({ });
    session.setSavedPages({ });
    session.setExportedFiles({ });
    session.setExportOrder({ });
    if (!session.hasBooks())
        return;

    const QString pathA = session.bookPath(Book::A);
    const QString pathB = session.bookPath(Book::B);
    const auto found = plans().constFind(planKey(pathA, pathB));
    if (found == plans().constEnd())
        return;

    const RuntimeExportPlan &plan = *found;
    const bool storedFirstIsB = sessionBookKey(plan.pathA) == sessionBookKey(pathB) && sessionBookKey(plan.pathB) == sessionBookKey(pathA);
    const auto turn = [storedFirstIsB](const PageRef &page) {
        return storedFirstIsB ? turnedPage(page) : page;
    };
    const auto validPage = [&session](const PageRef &page) {
        return page.page >= 0 && page.page < session.pageCount(page.book);
    };

    QSet<PageRef> deleted;
    for (const PageRef &page : plan.deleted) {
        const PageRef turned = turn(page);
        if (validPage(turned))
            deleted.insert(turned);
    }
    QSet<PageRef> saved;
    for (const PageRef &page : plan.saved) {
        const PageRef turned = turn(page);
        if (validPage(turned))
            saved.insert(turned);
    }
    saved.subtract(deleted);
    session.setDeletedPages(deleted);
    session.setSavedPages(saved);

    QVector<PageRef> order;
    order.reserve(plan.order.size());
    for (const PageRef &page : plan.order) {
        const PageRef turned = turn(page);
        if (validPage(turned))
            order.append(turned);
    }
    session.setExportOrder(order);
    session.setExportedFiles(plan.exportedFiles);
}

void forgetRuntimeExportPlans()
{
    plans().clear();
}

} // namespace Dupl
} // namespace Compare
} // namespace YACReader

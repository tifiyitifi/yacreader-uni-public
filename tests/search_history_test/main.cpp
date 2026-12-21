// Search history of the library search field.
//
// Only the store is exercised here: the window decides when a search is recorded, the store
// owns what is kept and how a typed string filters the entries.
#include "search_history/search_history_store.h"

#include <QSettings>
#include <QTemporaryDir>
#include <QtTest>

#include <memory>

using namespace SearchHistory;

class SearchHistoryTest : public QObject
{
    Q_OBJECT

private slots:
    void init();
    void cleanup();

    void recordsNewestFirst();
    void dedupesAndMovesToFront();
    void trimsAndDropsEmpty();
    void truncatesLongEntries();
    void clampsMaxItems();
    void removesOneAndClearsAll();
    void disabledStoresNothing();
    void matchesTokensInAnyOrder();

private:
    std::unique_ptr<QTemporaryDir> dir;
    std::unique_ptr<QSettings> settings;
    std::unique_ptr<Store> store;
};

void SearchHistoryTest::init()
{
    dir = std::make_unique<QTemporaryDir>();
    QVERIFY(dir->isValid());
    settings = std::make_unique<QSettings>(dir->filePath(QStringLiteral("test.ini")), QSettings::IniFormat);
    // The window keeps its settings in the "libraryConfig" group, and the store has to live in
    // the same group as the rest of the window state.
    settings->beginGroup(QStringLiteral("libraryConfig"));
    store = std::make_unique<Store>(settings.get());
}

void SearchHistoryTest::cleanup()
{
    store.reset();
    settings.reset();
    dir.reset();
}

void SearchHistoryTest::recordsNewestFirst()
{
    store->record(QStringLiteral("one"));
    store->record(QStringLiteral("two"));

    QCOMPARE(store->items(), (QStringList { QStringLiteral("two"), QStringLiteral("one") }));
}

void SearchHistoryTest::dedupesAndMovesToFront()
{
    store->record(QStringLiteral("one"));
    store->record(QStringLiteral("two"));
    store->record(QStringLiteral("one"));

    QCOMPARE(store->items(), (QStringList { QStringLiteral("one"), QStringLiteral("two") }));
}

void SearchHistoryTest::trimsAndDropsEmpty()
{
    store->record(QStringLiteral("  spaced  "));
    store->record(QStringLiteral("   "));
    store->record(QString());

    QCOMPARE(store->items(), QStringList { QStringLiteral("spaced") });
}

void SearchHistoryTest::truncatesLongEntries()
{
    store->record(QString(MaxEntryLength + 100, QLatin1Char('x')));

    QCOMPARE(store->items().size(), 1);
    QCOMPARE(store->items().first().size(), MaxEntryLength);
}

void SearchHistoryTest::clampsMaxItems()
{
    QCOMPARE(store->maxItems(), DefaultMaxItems);

    store->setMaxItems(MaxMaxItems + 1);
    QCOMPARE(store->maxItems(), MaxMaxItems);

    store->setMaxItems(0);
    QCOMPARE(store->maxItems(), MinMaxItems);

    // Lowering the cap cuts what is already there, right away.
    store->setMaxItems(5);
    for (int i = 0; i < 7; ++i)
        store->record(QStringLiteral("search %1").arg(i));

    QCOMPARE(store->items().size(), 5);
    QCOMPARE(store->items().first(), QStringLiteral("search 6"));
    QCOMPARE(store->items().last(), QStringLiteral("search 2"));
}

void SearchHistoryTest::removesOneAndClearsAll()
{
    store->record(QStringLiteral("one"));
    store->record(QStringLiteral("two"));
    store->record(QStringLiteral("three"));

    store->removeAt(1);
    QCOMPARE(store->items(), (QStringList { QStringLiteral("three"), QStringLiteral("one") }));

    // Out of range is a no-op, not a crash.
    store->removeAt(-1);
    store->removeAt(99);
    QCOMPARE(store->items().size(), 2);

    store->clear();
    QVERIFY(store->items().isEmpty());
}

void SearchHistoryTest::disabledStoresNothing()
{
    store->setEnabled(false);
    QVERIFY(!store->enabled());

    store->record(QStringLiteral("secret"));
    QVERIFY(store->items().isEmpty());
    QVERIFY(!settings->contains(ItemsKey));

    // Turning it back on keeps working like nothing happened.
    store->setEnabled(true);
    store->record(QStringLiteral("kept"));
    QCOMPARE(store->items(), QStringList { QStringLiteral("kept") });
}

void SearchHistoryTest::matchesTokensInAnyOrder()
{
    const QStringList expected { QStringLiteral("a"), QStringLiteral("b") };
    QCOMPARE(tokens(QStringLiteral("  a   b  ")), expected);

    // The same free-text search the library does: every token is a case-insensitive substring.
    QVERIFY(matches(QStringLiteral("ability"), expected));
    QVERIFY(matches(QStringLiteral("applblue"), expected));
    QVERIFY(!matches(QStringLiteral("zzz only"), expected));
    QVERIFY(!matches(QStringLiteral("only a"), expected));
    QVERIFY(matches(QStringLiteral("ABILITY"), expected));

    // An empty text matches everything, which is how the popup shows the whole list.
    QVERIFY(matches(QStringLiteral("anything"), QStringList()));
    QVERIFY(matches(QStringLiteral("anything"), tokens(QString())));
}

QTEST_GUILESS_MAIN(SearchHistoryTest)

#include "main.moc"

#ifndef SEARCH_HISTORY_STORE_H
#define SEARCH_HISTORY_STORE_H

#include <QString>
#include <QStringList>

class QSettings;

// The search history of the library search field. The keys live here, not in
// common/yacreader_global_gui.h, so this slice can be dropped as a whole and so it does not
// add entries to a header another branch is editing.
namespace SearchHistory {

constexpr auto EnabledKey = "SEARCH_HISTORY_ENABLED"; // bool, default true
constexpr auto ItemsKey = "SEARCH_HISTORY"; // QStringList, newest first
constexpr auto MaxItemsKey = "SEARCH_HISTORY_MAX_ITEMS"; // int, default 100, 1..10000

constexpr int DefaultMaxItems = 100;
constexpr int MinMaxItems = 1;
constexpr int MaxMaxItems = 10000;
// one entry is cut here so a huge paste cannot grow the ini without bound
constexpr int MaxEntryLength = 200;
// the popup shows this many history rows; the rest is reached with its scrollbar
constexpr int MaxVisibleRows = 25;

// Records one search. The trim, the case-sensitive duplicate that moves to the front and the
// cap all live here, so the window only has to decide *when* a search was made. A disabled
// store writes nothing at all: turning the feature off has to leave the ini untouched.
class Store
{
public:
    explicit Store(QSettings *settings);

    bool enabled() const;
    void setEnabled(bool enabled);

    int maxItems() const;
    // clamped to MinMaxItems..MaxMaxItems; the stored entries are cut right away
    void setMaxItems(int value);

    QStringList items() const;
    void record(const QString &query);
    void removeAt(int index);
    void clear();

private:
    QSettings *settings;
};

// The matching of the popup mirrors the real search (db/query_parser.cpp): the text is split
// on white space, every token has to be a case-insensitive substring, and the order of the
// tokens does not matter. So "a b" finds "ability" and "applblue", like the search itself.
QStringList tokens(const QString &text);
// An empty token list matches everything.
bool matches(const QString &entry, const QStringList &tokens);

}

#endif

#include "search_history_store.h"

#include <QRegularExpression>
#include <QSettings>

namespace SearchHistory {

Store::Store(QSettings *settings)
    : settings(settings)
{
}

bool Store::enabled() const
{
    return settings->value(EnabledKey, true).toBool();
}

void Store::setEnabled(bool enabled)
{
    settings->setValue(EnabledKey, enabled);
    // history is user data: keep it on disk as soon as it is decided, not when the app exits
    settings->sync();
}

int Store::maxItems() const
{
    return qBound(MinMaxItems, settings->value(MaxItemsKey, DefaultMaxItems).toInt(), MaxMaxItems);
}

void Store::setMaxItems(int value)
{
    const int clamped = qBound(MinMaxItems, value, MaxMaxItems);
    settings->setValue(MaxItemsKey, clamped);

    auto list = items();
    if (list.size() > clamped) {
        while (list.size() > clamped)
            list.removeLast();
        settings->setValue(ItemsKey, list);
    }
    settings->sync();
}

QStringList Store::items() const
{
    return settings->value(ItemsKey).toStringList();
}

void Store::record(const QString &query)
{
    if (!enabled())
        return;

    auto text = query.trimmed();
    if (text.isEmpty())
        return;
    if (text.size() > MaxEntryLength)
        text.truncate(MaxEntryLength);

    auto list = items();
    list.removeAll(text);
    list.prepend(text);

    const int cap = maxItems();
    while (list.size() > cap)
        list.removeLast();

    settings->setValue(ItemsKey, list);
    settings->sync();
}

void Store::removeAt(int index)
{
    auto list = items();
    if (index < 0 || index >= list.size())
        return;

    list.removeAt(index);
    settings->setValue(ItemsKey, list);
    settings->sync();
}

void Store::clear()
{
    settings->remove(ItemsKey);
    settings->sync();
}

QStringList tokens(const QString &text)
{
    return text.split(QRegularExpression(QStringLiteral("\\s+")), Qt::SkipEmptyParts);
}

bool matches(const QString &entry, const QStringList &tokens)
{
    for (const auto &token : tokens) {
        if (!entry.contains(token, Qt::CaseInsensitive))
            return false;
    }

    return true;
}

}

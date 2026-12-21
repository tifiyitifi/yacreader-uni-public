#include "random_comic_history.h"

#include "random_comic.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLockFile>
#include <QSaveFile>
#include <QSet>

namespace YACReader {

namespace {

constexpr int kHistoryFileVersion = 1;
constexpr int kLockTimeoutMs = 250;

QStringList readHistoryEntries(const QString &path)
{
    QStringList entries;
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
        return entries;

    QJsonParseError error;
    const auto document = QJsonDocument::fromJson(file.readAll(), &error);
    if (error.error != QJsonParseError::NoError || !document.isObject())
        return entries;

    const auto array = document.object().value(QStringLiteral("entries")).toArray();
    for (const auto &value : array) {
        if (value.isString() && !value.toString().isEmpty())
            entries.append(value.toString());
    }
    return entries;
}

}

QString randomHistoryKeyForLibrary(qulonglong libraryId, qint64 comicId)
{
    // The separator cannot appear in a numeric id; it keeps the key unambiguous without
    // colliding with a path that happens to contain a colon.
    return QStringLiteral("L") + QString::number(libraryId) + QChar(0x1f) + QString::number(comicId);
}

QString randomHistoryKeyForFile(const QString &filePath)
{
    return QStringLiteral("F") + QDir::cleanPath(filePath);
}

QString randomComicHistoryFilePath()
{
    return QDir(getCommonSettingsPath()).filePath(QStringLiteral("random_comic_history.json"));
}

double RandomComicHistory::multiplier(const QString &key, const RandomComicPreferences &preferences) const
{
    const auto it = ranks.constFind(key);
    if (it == ranks.constEnd())
        return 1.0;
    return randomHistoryMultiplier(it.value(), count, preferences);
}

RandomComicHistory loadRandomComicHistory(int limit)
{
    RandomComicHistory history;
    if (limit <= 0)
        return history;
    const QString path = randomComicHistoryFilePath();
    if (!QFileInfo::exists(path))
        return history;

    QLockFile lock(path + QStringLiteral(".lock"));
    if (!lock.tryLock(kLockTimeoutMs))
        return history;

    const QStringList entries = readHistoryEntries(path);
    QSet<QString> seen;
    for (const auto &entry : entries) {
        if (history.count >= limit)
            break;
        if (seen.contains(entry))
            continue;
        seen.insert(entry);
        history.ranks.insert(entry, history.count);
        ++history.count;
    }
    lock.unlock();
    return history;
}

void recordRandomComic(const QString &key, int limit)
{
    if (key.isEmpty() || limit <= 0)
        return;

    QDir().mkpath(getCommonSettingsPath());
    const QString path = randomComicHistoryFilePath();
    QLockFile lock(path + QStringLiteral(".lock"));
    if (!lock.tryLock(kLockTimeoutMs))
        return;

    QStringList entries = readHistoryEntries(path);
    entries.removeAll(key);
    entries.prepend(key);
    while (entries.size() > limit)
        entries.removeLast();

    QJsonArray array;
    for (const auto &entry : entries)
        array.append(entry);
    QJsonObject object;
    object.insert(QStringLiteral("version"), kHistoryFileVersion);
    object.insert(QStringLiteral("entries"), array);

    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly)) {
        lock.unlock();
        return;
    }
    file.write(QJsonDocument(object).toJson(QJsonDocument::Compact));
    if (!file.commit()) {
        lock.unlock();
        return;
    }
    lock.unlock();
}

}

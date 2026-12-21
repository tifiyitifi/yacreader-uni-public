#include "spread_override_store.h"

#include "spread_storage.h"

#include <QDataStream>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QSaveFile>
#include <QSqlQuery>
#include <QStandardPaths>
#include <QVariant>

#include <algorithm>

namespace SpreadJoin {
namespace {

constexpr quint32 kSpreadMagic = 0x5953454A; // "YS EJ"
constexpr int kFormatVersion = 1;
constexpr int kMaxCachedBooks = 64;

QString directoryOverride;

QString filePathFor(const QString &comicPath)
{
    return QDir(SpreadOverrideStore::directory()).filePath(SpreadOverrideStore::keyFor(comicPath) + ".bin");
}

void trim()
{
    QDir dir(SpreadOverrideStore::directory());
    QFileInfoList entries = dir.entryInfoList(QStringList { "*.bin" }, QDir::Files, QDir::Time);
    for (int index = kMaxCachedBooks; index < entries.size(); ++index) {
        QFile::remove(entries.at(index).absoluteFilePath());
    }
}

QByteArray encodeOverrides(const QHash<int, SpreadAnalysis> &overrides)
{
    QList<int> pages = overrides.keys();
    std::sort(pages.begin(), pages.end());

    QByteArray data;
    QDataStream stream(&data, QIODevice::WriteOnly);
    stream.setVersion(QDataStream::Qt_6_0);
    stream << kSpreadMagic << kFormatVersion << int(pages.size());
    for (int page : pages) {
        const SpreadAnalysis &analysis = overrides.value(page);
        stream << page << analysis.continuous << int(analysis.seamSide) << analysis.trimA << analysis.trimB
               << analysis.overlap;
    }
    return data;
}

bool decodeOverrides(const QByteArray &data, QHash<int, SpreadAnalysis> *overrides)
{
    if (overrides == nullptr || data.isEmpty()) {
        return false;
    }

    QDataStream stream(data);
    stream.setVersion(QDataStream::Qt_6_0);

    quint32 magic = 0;
    int formatVersion = 0;
    int count = 0;
    stream >> magic >> formatVersion >> count;
    if (stream.status() != QDataStream::Ok || magic != kSpreadMagic || formatVersion != kFormatVersion || count < 0 ||
        count > 100000) {
        return false;
    }

    QHash<int, SpreadAnalysis> loaded;
    loaded.reserve(count);
    for (int index = 0; index < count; ++index) {
        int page = -1;
        bool continuous = false;
        int seamSide = 0;
        int trimA = 0;
        int trimB = 0;
        int overlap = 0;
        stream >> page >> continuous >> seamSide >> trimA >> trimB >> overlap;
        if (stream.status() != QDataStream::Ok || page < 0 || seamSide < 0 || seamSide > 2 || trimA < 0 ||
            trimB < 0 || overlap < 0) {
            return false;
        }
        SpreadAnalysis analysis;
        analysis.continuous = continuous;
        analysis.seamSide = static_cast<SeamSide>(seamSide);
        analysis.trimA = trimA;
        analysis.trimB = trimB;
        analysis.overlap = overlap;
        analysis.aHasContent = continuous;
        analysis.bHasContent = continuous;
        if (continuous) {
            analysis.score = 1.0f;
        }
        loaded.insert(page, analysis);
    }

    *overrides = loaded;
    return true;
}

bool decodeFile(const QString &comicPath, QHash<int, SpreadAnalysis> *overrides)
{
    QFile file(filePathFor(comicPath));
    if (!file.open(QIODevice::ReadOnly)) {
        return false;
    }
    return decodeOverrides(file.readAll(), overrides);
}

bool writeFile(const QString &comicPath, const QHash<int, SpreadAnalysis> &overrides)
{
    QDir().mkpath(SpreadOverrideStore::directory());

    QSaveFile file(filePathFor(comicPath));
    if (!file.open(QIODevice::WriteOnly)) {
        return false;
    }
    file.write(encodeOverrides(overrides));
    if (!file.commit()) {
        return false;
    }
    trim();
    return true;
}

bool loadFromDatabase(const SpreadStoreKey &key, QHash<int, SpreadAnalysis> *overrides)
{
    detail::Database database(key.libraryRoot);
    if (!database.isOpen() || !database.hasTable(QStringLiteral("spread_override"))) {
        return false;
    }

    QSqlQuery query(database.handle());
    query.prepare(QStringLiteral("SELECT verdicts FROM spread_override WHERE comic_info_id = :id"));
    query.bindValue(QStringLiteral(":id"), key.comicInfoId);
    if (!query.exec() || !query.next()) {
        return false;
    }
    return decodeOverrides(query.value(0).toByteArray(), overrides);
}

bool saveToDatabase(const SpreadStoreKey &key, const QHash<int, SpreadAnalysis> &overrides)
{
    detail::Database database(key.libraryRoot);
    if (!database.isOpen() || !database.hasTable(QStringLiteral("spread_override"))) {
        return false;
    }

    QSqlQuery query(database.handle());
    query.prepare(QStringLiteral("INSERT OR REPLACE INTO spread_override (comic_info_id, verdicts, updated) "
                                 "VALUES (:id, :verdicts, :updated)"));
    query.bindValue(QStringLiteral(":id"), key.comicInfoId);
    query.bindValue(QStringLiteral(":verdicts"), encodeOverrides(overrides));
    query.bindValue(QStringLiteral(":updated"), QDateTime::currentSecsSinceEpoch());
    return query.exec();
}

bool removeFromDatabase(const SpreadStoreKey &key)
{
    detail::Database database(key.libraryRoot);
    if (!database.isOpen() || !database.hasTable(QStringLiteral("spread_override"))) {
        return true;
    }
    QSqlQuery query(database.handle());
    query.prepare(QStringLiteral("DELETE FROM spread_override WHERE comic_info_id = :id"));
    query.bindValue(QStringLiteral(":id"), key.comicInfoId);
    return query.exec();
}

} // namespace

QString SpreadOverrideStore::directory()
{
    if (!directoryOverride.isEmpty()) {
        return directoryOverride;
    }
    return QDir(QStandardPaths::writableLocation(QStandardPaths::CacheLocation))
            .filePath(QStringLiteral("spreadjoin"));
}

void SpreadOverrideStore::setDirectoryForTesting(const QString &directory)
{
    directoryOverride = directory;
}

void SpreadOverrideStore::clearDirectoryOverride()
{
    directoryOverride.clear();
}

QString SpreadOverrideStore::keyFor(const QString &comicPath)
{
    return storageKey(comicPath, kFormatVersion);
}

bool SpreadOverrideStore::load(const SpreadStoreKey &key, QHash<int, SpreadAnalysis> *overrides)
{
    if (overrides == nullptr) {
        return false;
    }
    overrides->clear();
    if (key.comicPath.isEmpty()) {
        return false;
    }

    QHash<int, SpreadAnalysis> fromFile;
    if (decodeFile(key.comicPath, &fromFile) && !fromFile.isEmpty()) {
        if (key.usesDatabase()) {
            if (saveToDatabase(key, fromFile)) {
                QFile::remove(filePathFor(key.comicPath));
            }
        }
        *overrides = fromFile;
        return true;
    }

    if (key.usesDatabase()) {
        return loadFromDatabase(key, overrides);
    }
    return false;
}

bool SpreadOverrideStore::save(const SpreadStoreKey &key, const QHash<int, SpreadAnalysis> &overrides)
{
    if (key.comicPath.isEmpty()) {
        return false;
    }
    if (overrides.isEmpty()) {
        return remove(key);
    }

    if (key.usesDatabase() && saveToDatabase(key, overrides)) {
        QFile::remove(filePathFor(key.comicPath));
        return true;
    }
    return writeFile(key.comicPath, overrides);
}

bool SpreadOverrideStore::remove(const SpreadStoreKey &key)
{
    if (key.comicPath.isEmpty()) {
        return false;
    }

    bool removed = true;
    if (key.usesDatabase()) {
        removed = removeFromDatabase(key);
    }
    const QString path = filePathFor(key.comicPath);
    if (QFileInfo::exists(path)) {
        removed = QFile::remove(path) && removed;
    }
    return removed;
}

void SpreadOverrideStore::clear()
{
    QDir dir(directory());
    const QFileInfoList entries = dir.entryInfoList(QStringList { "*.bin" }, QDir::Files);
    for (const QFileInfo &entry : entries) {
        QFile::remove(entry.absoluteFilePath());
    }
}

} // namespace SpreadJoin

#include "spread_state_store.h"

#include "spread_storage.h"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QSaveFile>
#include <QSqlQuery>
#include <QStandardPaths>
#include <QVariant>

namespace SpreadJoin {
namespace {

QString directoryOverride;
constexpr int kMaxCachedBooks = 64;

void trim()
{
    QDir dir(SpreadStateStore::directory());
    const QFileInfoList entries = dir.entryInfoList(QStringList { QStringLiteral("*.scan") }, QDir::Files, QDir::Time);
    for (int index = kMaxCachedBooks; index < entries.size(); ++index) {
        QFile::remove(entries.at(index).absoluteFilePath());
    }
}

bool decodeFile(const QString &comicPath, ScanState *state)
{
    QFile file(SpreadStateStore::filePathFor(comicPath));
    if (!file.open(QIODevice::ReadOnly)) {
        return false;
    }
    return decodeScanState(file.readAll(), state);
}

bool writeFile(const QString &comicPath, const ScanState &state)
{
    QDir directory(SpreadStateStore::directory());
    if (!directory.exists() && !directory.mkpath(QStringLiteral("."))) {
        return false;
    }

    QSaveFile file(SpreadStateStore::filePathFor(comicPath));
    if (!file.open(QIODevice::WriteOnly)) {
        return false;
    }
    file.write(encodeScanState(state));
    if (!file.commit()) {
        return false;
    }
    trim();
    return true;
}

bool loadFromDatabase(const SpreadStoreKey &key, ScanState *state)
{
    detail::Database database(key.libraryRoot);
    if (!database.isOpen() || !database.hasTable(QStringLiteral("spread_state"))) {
        return false;
    }

    QSqlQuery query(database.handle());
    query.prepare(QStringLiteral("SELECT state FROM spread_state WHERE comic_info_id = :id"));
    query.bindValue(QStringLiteral(":id"), key.comicInfoId);
    if (!query.exec() || !query.next()) {
        return false;
    }
    const QByteArray data = query.value(0).toByteArray();
    return decodeScanState(data, state);
}

bool saveToDatabase(const SpreadStoreKey &key, const ScanState &state)
{
    detail::Database database(key.libraryRoot);
    if (!database.isOpen() || !database.hasTable(QStringLiteral("spread_state"))) {
        return false;
    }

    QSqlQuery query(database.handle());
    query.prepare(QStringLiteral("INSERT OR REPLACE INTO spread_state "
                                 "(comic_info_id, detector_version, sensitivity, max_overlap, page_count, "
                                 "scanned_through, aborted, state, updated) "
                                 "VALUES (:id, :detector, :sensitivity, :overlap, :pages, :through, :aborted, "
                                 ":state, :updated)"));
    query.bindValue(QStringLiteral(":id"), key.comicInfoId);
    query.bindValue(QStringLiteral(":detector"), state.detectorVersion);
    query.bindValue(QStringLiteral(":sensitivity"), state.sensitivity);
    query.bindValue(QStringLiteral(":overlap"), state.maxOverlap);
    query.bindValue(QStringLiteral(":pages"), state.pageCount);
    query.bindValue(QStringLiteral(":through"), state.scannedThrough);
    query.bindValue(QStringLiteral(":aborted"), state.aborted ? 1 : 0);
    query.bindValue(QStringLiteral(":state"), encodeScanState(state));
    query.bindValue(QStringLiteral(":updated"), QDateTime::currentSecsSinceEpoch());
    return query.exec();
}

bool removeFromDatabase(const SpreadStoreKey &key)
{
    detail::Database database(key.libraryRoot);
    if (!database.isOpen() || !database.hasTable(QStringLiteral("spread_state"))) {
        return true;
    }
    QSqlQuery query(database.handle());
    query.prepare(QStringLiteral("DELETE FROM spread_state WHERE comic_info_id = :id"));
    query.bindValue(QStringLiteral(":id"), key.comicInfoId);
    return query.exec();
}

} // namespace

QString SpreadStateStore::directory()
{
    if (!directoryOverride.isEmpty()) {
        return directoryOverride;
    }
    return QDir(QStandardPaths::writableLocation(QStandardPaths::CacheLocation))
            .filePath(QStringLiteral("spreadjoin"));
}

QString SpreadStateStore::filePathFor(const QString &comicPath)
{
    return QDir(directory()).filePath(storageKey(comicPath, kSpreadScanFormatVersion) + QStringLiteral(".scan"));
}

void SpreadStateStore::setDirectoryForTesting(const QString &directory)
{
    directoryOverride = directory;
}

void SpreadStateStore::clearDirectoryOverride()
{
    directoryOverride.clear();
}

bool SpreadStateStore::load(const SpreadStoreKey &key, ScanState *state)
{
    if (state == nullptr || key.comicPath.isEmpty()) {
        return false;
    }
    // A failed load leaves no half map behind: callers test the result, but a
    // corrupt store must not be read as the previous state.
    *state = ScanState();

    // A file left behind is the newest write: it was written because the
    // database could not take it. It wins, and moves in now.
    ScanState fromFile;
    if (decodeFile(key.comicPath, &fromFile) && !fromFile.isEmpty()) {
        if (key.usesDatabase()) {
            if (saveToDatabase(key, fromFile)) {
                QFile::remove(filePathFor(key.comicPath));
            }
        }
        *state = fromFile;
        return true;
    }

    if (key.usesDatabase()) {
        return loadFromDatabase(key, state);
    }
    return false;
}

bool SpreadStateStore::save(const SpreadStoreKey &key, const ScanState &state)
{
    if (key.comicPath.isEmpty() || state.isEmpty()) {
        clear(key);
        return true;
    }

    if (key.usesDatabase() && saveToDatabase(key, state)) {
        QFile::remove(filePathFor(key.comicPath));
        return true;
    }
    return writeFile(key.comicPath, state);
}

void SpreadStateStore::clear(const SpreadStoreKey &key)
{
    if (key.comicPath.isEmpty()) {
        return;
    }
    if (key.usesDatabase()) {
        removeFromDatabase(key);
    }
    QFile::remove(filePathFor(key.comicPath));
}

} // namespace SpreadJoin

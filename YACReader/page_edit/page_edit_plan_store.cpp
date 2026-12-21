#include "page_edit_plan_store.h"

#include "yacreader_global.h"

#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSqlDatabase>
#include <QSqlError>
#include <QSqlQuery>
#include <QStandardPaths>
#include <QThread>
#include <QVariant>

#include <algorithm>
#include <functional>

namespace YACReader {
namespace PageEdit {
namespace {

constexpr int kFormatVersion = 2;
QString directoryOverride;

QString canonicalPath(const QString &comicPath)
{
    return QDir::cleanPath(QFileInfo(comicPath).absoluteFilePath());
}

QString fileKeyFor(const QString &comicPath)
{
    // The path alone: a file that is rewritten keeps its plan. The case is folded
    // on Windows, where the same file can be named with either case.
    QString identity = canonicalPath(comicPath);
#ifdef Q_OS_WIN
    identity = identity.toLower();
#endif
    QCryptographicHash hash(QCryptographicHash::Sha1);
    hash.addData(identity.toUtf8());
    hash.addData(QByteArray::number(kFormatVersion));
    return QString::fromLatin1(hash.result().toHex());
}

QString filePathFor(const QString &comicPath)
{
    return QDir(PlanStore::directory()).filePath(fileKeyFor(comicPath) + QStringLiteral(".json"));
}

QString connectionNameFor(const QString &databasePath)
{
    return databasePath + QStringLiteral(":cutplan:") +
            QString::number(reinterpret_cast<quintptr>(QThread::currentThread()), 16);
}

// The database of one library, open for the length of one call. The reader and
// the library never share a connection: the name carries the thread.
class Database
{
public:
    explicit Database(const QString &libraryRoot)
        : path(YACReader::LibraryPaths::libraryDatabasePath(libraryRoot))
    {
        if (path.isEmpty() || !QFileInfo::exists(path)) {
            return;
        }

        name = connectionNameFor(path);
        db = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), name);
        db.setDatabaseName(path);
        db.setConnectOptions(QStringLiteral("QSQLITE_BUSY_TIMEOUT=2000"));
        opened = db.open();
    }

    ~Database()
    {
        if (!name.isEmpty()) {
            db.close();
            db = QSqlDatabase();
            QSqlDatabase::removeDatabase(name);
        }
    }

    bool isOpen() const { return opened; }
    QSqlDatabase &handle() { return db; }
    bool hasCutPlanTable() const
    {
        return opened && tableExists(QStringLiteral("cut_plan")) && tableExists(QStringLiteral("cut_copy"));
    }

private:
    bool tableExists(const QString &table) const
    {
        QSqlQuery query(db);
        query.prepare(QStringLiteral("SELECT name FROM sqlite_master WHERE type='table' AND name=:name"));
        query.bindValue(QStringLiteral(":name"), table);
        return query.exec() && query.next();
    }

    QString path;
    QString name;
    QSqlDatabase db;
    bool opened = false;
};

QString encodeRanges(const QList<Range> &ranges)
{
    QJsonArray array;
    for (const Range &range : ranges) {
        QJsonObject object;
        object.insert(QStringLiteral("first"), range.first);
        object.insert(QStringLiteral("last"), range.last);
        array.append(object);
    }
    return QString::fromUtf8(QJsonDocument(array).toJson(QJsonDocument::Compact));
}

QList<Range> decodeRanges(const QJsonArray &array)
{
    QList<Range> ranges;
    for (const QJsonValue &value : array) {
        if (!value.isObject()) {
            continue;
        }
        const QJsonObject object = value.toObject();
        Range range;
        range.first = object.value(QStringLiteral("first")).toInt(-1);
        range.last = object.value(QStringLiteral("last")).toInt(-1);
        if (range.first >= 0 && range.last >= range.first) {
            ranges.append(range);
        } else if (range.first >= 0 && range.last < 0) {
            range.last = -1;
            ranges.append(range);
        }
    }
    return ranges;
}

QList<Range> decodeRanges(const QString &text)
{
    return decodeRanges(QJsonDocument::fromJson(text.toUtf8()).array());
}

QString encodeRemoved(const QSet<int> &removed)
{
    QList<int> pages = removed.values();
    std::sort(pages.begin(), pages.end());
    QJsonArray array;
    for (const int page : std::as_const(pages)) {
        array.append(page);
    }
    return QString::fromUtf8(QJsonDocument(array).toJson(QJsonDocument::Compact));
}

QSet<int> decodeRemoved(const QJsonArray &array)
{
    QSet<int> removed;
    for (const QJsonValue &value : array) {
        const int page = value.toInt(-1);
        if (page >= 0) {
            removed.insert(page);
        }
    }
    return removed;
}

QSet<int> decodeRemoved(const QString &text)
{
    return decodeRemoved(QJsonDocument::fromJson(text.toUtf8()).array());
}

QJsonObject copyToJson(const SavedCopy &copy)
{
    QJsonObject object;
    object.insert(QStringLiteral("path"), copy.path);
    object.insert(QStringLiteral("rule"), copy.rule);
    object.insert(QStringLiteral("kept"), copy.keptPages);
    object.insert(QStringLiteral("source"), copy.sourcePages);
    object.insert(QStringLiteral("savedAt"), double(copy.savedAt));
    return object;
}

QJsonObject readJsonFile(const QString &path)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        return { };
    }
    const QJsonDocument document = QJsonDocument::fromJson(file.readAll());
    return document.isObject() ? document.object() : QJsonObject();
}

bool writeJsonFile(const QString &path, const QJsonObject &root)
{
    if (!QDir().mkpath(QFileInfo(path).absolutePath())) {
        return false;
    }

    QFile file(path + QStringLiteral(".part"));
    if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        return false;
    }
    file.write(QJsonDocument(root).toJson(QJsonDocument::Compact));
    file.close();

    QFile::remove(path);
    return QFile::rename(path + QStringLiteral(".part"), path);
}

bool readFilePlan(const QString &comicPath, StoredPlan *plan)
{
    const QString path = filePathFor(comicPath);
    QJsonObject root = readJsonFile(path);
    if (root.isEmpty()) {
        return false;
    }
    const int version = root.value(QStringLiteral("version")).toInt();
    if (version != 1 && version != kFormatVersion) {
        return false;
    }

    plan->ranges = decodeRanges(root.value(QStringLiteral("ranges")).toArray());
    plan->removed = decodeRemoved(root.value(QStringLiteral("removed")).toArray());
    plan->lastRule = root.value(QStringLiteral("lastRule")).toInt(1);
    plan->copies.clear();
    for (const QJsonValue &value : root.value(QStringLiteral("copies")).toArray()) {
        if (!value.isObject()) {
            continue;
        }
        const QJsonObject object = value.toObject();
        SavedCopy copy;
        copy.path = object.value(QStringLiteral("path")).toString();
        copy.rule = object.value(QStringLiteral("rule")).toInt(1);
        copy.keptPages = object.value(QStringLiteral("kept")).toInt();
        copy.sourcePages = object.value(QStringLiteral("source")).toInt();
        copy.savedAt = qint64(object.value(QStringLiteral("savedAt")).toDouble());
        if (!copy.path.isEmpty()) {
            plan->copies.append(copy);
        }
    }
    plan->valid = !plan->ranges.isEmpty() || !plan->removed.isEmpty();
    return true;
}

QJsonObject planToJson(const QString &comicPath, const StoredPlan &plan)
{
    QJsonArray ranges;
    for (const Range &range : plan.ranges) {
        QJsonObject object;
        object.insert(QStringLiteral("first"), range.first);
        object.insert(QStringLiteral("last"), range.last);
        ranges.append(object);
    }

    QList<int> removedPages = plan.removed.values();
    std::sort(removedPages.begin(), removedPages.end());
    QJsonArray removed;
    for (const int page : std::as_const(removedPages)) {
        removed.append(page);
    }

    QJsonArray copies;
    for (const SavedCopy &copy : plan.copies) {
        copies.append(copyToJson(copy));
    }

    QJsonObject root;
    root.insert(QStringLiteral("version"), kFormatVersion);
    root.insert(QStringLiteral("path"), canonicalPath(comicPath));
    root.insert(QStringLiteral("ranges"), ranges);
    root.insert(QStringLiteral("removed"), removed);
    root.insert(QStringLiteral("lastRule"), plan.lastRule);
    root.insert(QStringLiteral("copies"), copies);
    return root;
}

// The JSON of a book, updated in place so a save of the marks never drops the
// copies and a new copy never drops the marks.
bool updateFilePlan(const QString &comicPath, const std::function<void(StoredPlan &)> &change)
{
    StoredPlan plan;
    readFilePlan(comicPath, &plan);
    change(plan);
    plan.valid = !plan.ranges.isEmpty() || !plan.removed.isEmpty();

    if (!plan.valid && plan.copies.isEmpty()) {
        QFile::remove(filePathFor(comicPath));
        return false;
    }
    return writeJsonFile(filePathFor(comicPath), planToJson(comicPath, plan));
}

// A plan written before the record moved to the database carries the path it
// belongs to, so it can be found again without knowing the old key.
QString legacyFileFor(const QString &comicPath)
{
    const QString wanted = canonicalPath(comicPath);
    const QDir dir(PlanStore::directory());
    for (const QFileInfo &info : dir.entryInfoList({ QStringLiteral("*.json") }, QDir::Files)) {
        if (info.absoluteFilePath() == filePathFor(comicPath)) {
            continue;
        }
        const QJsonObject root = readJsonFile(info.absoluteFilePath());
        const int version = root.value(QStringLiteral("version")).toInt();
        if (version != 1 && version != kFormatVersion) {
            continue;
        }
        if (canonicalPath(root.value(QStringLiteral("path")).toString()) == wanted) {
            return info.absoluteFilePath();
        }
    }
    return QString();
}

void adoptLegacyFile(const QString &comicPath)
{
    if (QFile::exists(filePathFor(comicPath))) {
        return;
    }
    const QString legacy = legacyFileFor(comicPath);
    if (legacy.isEmpty()) {
        return;
    }
    QFile::rename(legacy, filePathFor(comicPath));
}

bool loadFromDatabase(const PlanKey &key, StoredPlan *plan)
{
    Database database(key.libraryRoot);
    if (!database.isOpen() || !database.hasCutPlanTable()) {
        return false;
    }

    QSqlQuery query(database.handle());
    query.prepare(QStringLiteral("SELECT ranges, removed, last_rule FROM cut_plan WHERE comic_info_id = :id"));
    query.bindValue(QStringLiteral(":id"), key.comicInfoId);
    if (!query.exec() || !query.next()) {
        return false;
    }

    plan->ranges = decodeRanges(query.value(0).toString());
    plan->removed = decodeRemoved(query.value(1).toString());
    plan->lastRule = query.value(2).toInt();
    plan->valid = !plan->ranges.isEmpty() || !plan->removed.isEmpty();
    return true;
}

bool saveToDatabase(const PlanKey &key, const StoredPlan &plan)
{
    Database database(key.libraryRoot);
    if (!database.isOpen() || !database.hasCutPlanTable()) {
        return false;
    }

    QSqlQuery query(database.handle());
    if (!plan.valid) {
        // Nothing to keep: the row goes, the copies stay.
        query.prepare(QStringLiteral("DELETE FROM cut_plan WHERE comic_info_id = :id"));
        query.bindValue(QStringLiteral(":id"), key.comicInfoId);
        return query.exec();
    }

    query.prepare(QStringLiteral("INSERT INTO cut_plan (comic_info_id, ranges, removed, last_rule, updated) "
                                 "VALUES (:id, :ranges, :removed, :rule, :updated) "
                                 "ON CONFLICT(comic_info_id) DO UPDATE SET ranges = excluded.ranges, "
                                 "removed = excluded.removed, last_rule = excluded.last_rule, updated = excluded.updated"));
    query.bindValue(QStringLiteral(":id"), key.comicInfoId);
    query.bindValue(QStringLiteral(":ranges"), encodeRanges(plan.ranges));
    query.bindValue(QStringLiteral(":removed"), encodeRemoved(plan.removed));
    query.bindValue(QStringLiteral(":rule"), plan.lastRule);
    query.bindValue(QStringLiteral(":updated"), QDateTime::currentSecsSinceEpoch());
    return query.exec();
}

QList<SavedCopy> fileCopies(const QString &comicPath)
{
    StoredPlan fromFile;
    if (!readFilePlan(comicPath, &fromFile)) {
        return { };
    }
    return fromFile.copies;
}

bool addCopyToDatabase(const PlanKey &key, const SavedCopy &copy)
{
    Database database(key.libraryRoot);
    if (!database.isOpen() || !database.hasCutPlanTable()) {
        return false;
    }

    QSqlQuery query(database.handle());
    query.prepare(QStringLiteral("INSERT INTO cut_copy (comic_info_id, path, rule, kept_pages, source_pages, saved_at) "
                                 "VALUES (:id, :path, :rule, :kept, :source, :savedAt) "
                                 "ON CONFLICT(comic_info_id, path) DO UPDATE SET rule = excluded.rule, "
                                 "kept_pages = excluded.kept_pages, source_pages = excluded.source_pages, "
                                 "saved_at = excluded.saved_at"));
    query.bindValue(QStringLiteral(":id"), key.comicInfoId);
    query.bindValue(QStringLiteral(":path"), copy.path);
    query.bindValue(QStringLiteral(":rule"), copy.rule);
    query.bindValue(QStringLiteral(":kept"), copy.keptPages);
    query.bindValue(QStringLiteral(":source"), copy.sourcePages);
    query.bindValue(QStringLiteral(":savedAt"), copy.savedAt);
    return query.exec();
}

// The database can take a write now, and the file is about to be removed with it: anything
// the file alone still holds has to move in first, or removing it would be the only record
// gone. The marks the caller just wrote are already in the database, so this rescues the
// copies; the marks of a whole record are moved by migrateToDatabase().
void rescueFileCopies(const PlanKey &key)
{
    bool allStored = true;
    for (const SavedCopy &copy : fileCopies(key.comicPath)) {
        if (!addCopyToDatabase(key, copy)) {
            allStored = false;
        }
    }
    if (allStored) {
        QFile::remove(filePathFor(key.comicPath));
    }
}

void removeDatabaseRows(const PlanKey &key)
{
    Database database(key.libraryRoot);
    if (!database.isOpen() || !database.hasCutPlanTable()) {
        return;
    }
    for (const QString &table : { QStringLiteral("cut_plan"), QStringLiteral("cut_copy") }) {
        QSqlQuery query(database.handle());
        query.prepare(QStringLiteral("DELETE FROM ") + table + QStringLiteral(" WHERE comic_info_id = :id"));
        query.bindValue(QStringLiteral(":id"), key.comicInfoId);
        query.exec();
    }
}

// A plan that exists only as a file (written while the database was locked, or
// before the table existed) is moved into the database once it can take it.
void migrateToDatabase(const PlanKey &key, const StoredPlan &plan)
{
    if (!saveToDatabase(key, plan)) {
        return;
    }
    for (const SavedCopy &copy : plan.copies) {
        if (!addCopyToDatabase(key, copy)) {
            // The file is still the only record of this copy: keep the rest with it.
            return;
        }
    }
    QFile::remove(filePathFor(key.comicPath));
}

} // namespace

QString PlanStore::directory()
{
    if (!directoryOverride.isEmpty()) {
        return directoryOverride;
    }
    return QDir(QStandardPaths::writableLocation(QStandardPaths::AppDataLocation)).filePath(QStringLiteral("page_edit"));
}

QString PlanStore::keyFor(const QString &comicPath)
{
    return fileKeyFor(comicPath);
}

void PlanStore::setDirectoryForTesting(const QString &directory)
{
    directoryOverride = directory;
}

void PlanStore::clearDirectoryOverride()
{
    directoryOverride.clear();
}

bool PlanStore::load(const PlanKey &key, StoredPlan *plan)
{
    if (plan == nullptr || key.comicPath.isEmpty()) {
        return false;
    }
    *plan = StoredPlan();
    plan->copies = PlanStore::copies(key);

    // A file left behind is the newest write: it was written because the
    // database could not take it. It wins, and moves in now.
    adoptLegacyFile(key.comicPath);
    StoredPlan fromFile;
    if (readFilePlan(key.comicPath, &fromFile)) {
        const QList<SavedCopy> copies = plan->copies;
        *plan = fromFile;
        plan->copies = copies;
        if (key.usesDatabase()) {
            migrateToDatabase(key, *plan);
        }
        return true;
    }

    if (key.usesDatabase() && loadFromDatabase(key, plan)) {
        return true;
    }

    return !plan->copies.isEmpty();
}

bool PlanStore::save(const PlanKey &key, const StoredPlan &plan)
{
    if (key.comicPath.isEmpty()) {
        return false;
    }

    const bool hasMarks = !plan.ranges.isEmpty() || !plan.removed.isEmpty();
    StoredPlan stored = plan;
    stored.valid = hasMarks;

    if (key.usesDatabase() && saveToDatabase(key, stored)) {
        // The file can be the only record of copies written while the database was locked.
        // The marks are just in; the copies go in before the file that keeps them goes.
        rescueFileCopies(key);
        return hasMarks;
    }

    return updateFilePlan(key.comicPath, [&plan](StoredPlan &target) {
        target.ranges = plan.ranges;
        target.removed = plan.removed;
        target.lastRule = plan.lastRule;
    });
}

void PlanStore::clearMarks(const PlanKey &key)
{
    if (key.comicPath.isEmpty()) {
        return;
    }

    StoredPlan empty;
    empty.lastRule = 1;
    save(key, empty);
}

void PlanStore::forget(const PlanKey &key)
{
    if (key.comicPath.isEmpty()) {
        return;
    }
    if (key.usesDatabase()) {
        removeDatabaseRows(key);
    }
    QFile::remove(filePathFor(key.comicPath));
}

QList<SavedCopy> PlanStore::copies(const PlanKey &key)
{
    QList<SavedCopy> copies;

    if (key.usesDatabase()) {
        Database database(key.libraryRoot);
        if (database.isOpen() && database.hasCutPlanTable()) {
            QSqlQuery query(database.handle());
            query.prepare(QStringLiteral("SELECT path, rule, kept_pages, source_pages, saved_at FROM cut_copy "
                                         "WHERE comic_info_id = :id ORDER BY saved_at DESC, id DESC"));
            query.bindValue(QStringLiteral(":id"), key.comicInfoId);
            if (query.exec()) {
                while (query.next()) {
                    SavedCopy copy;
                    copy.path = query.value(0).toString();
                    copy.rule = query.value(1).toInt();
                    copy.keptPages = query.value(2).toInt();
                    copy.sourcePages = query.value(3).toInt();
                    copy.savedAt = query.value(4).toLongLong();
                    copies.append(copy);
                }
            }
        }
    }

    // A plan left in the settings folder (written while the database was locked)
    // can carry copies the database does not know yet: they are merged, newest
    // wins for the same file.
    StoredPlan filePlan;
    if (readFilePlan(key.comicPath, &filePlan)) {
        for (const SavedCopy &copy : std::as_const(filePlan.copies)) {
            bool found = false;
            for (SavedCopy &existing : copies) {
                if (existing.path == copy.path) {
                    found = true;
                    if (copy.savedAt > existing.savedAt) {
                        existing = copy;
                    }
                    break;
                }
            }
            if (!found) {
                copies.append(copy);
            }
        }
        std::sort(copies.begin(), copies.end(), [](const SavedCopy &left, const SavedCopy &right) {
            return left.savedAt > right.savedAt;
        });
    }

    // A copy that has been moved or deleted is not offered again.
    QList<SavedCopy> alive;
    for (const SavedCopy &copy : std::as_const(copies)) {
        if (QFileInfo::exists(copy.path)) {
            alive.append(copy);
            continue;
        }
        if (key.usesDatabase()) {
            Database database(key.libraryRoot);
            if (database.isOpen() && database.hasCutPlanTable()) {
                QSqlQuery query(database.handle());
                query.prepare(QStringLiteral("DELETE FROM cut_copy WHERE comic_info_id = :id AND path = :path"));
                query.bindValue(QStringLiteral(":id"), key.comicInfoId);
                query.bindValue(QStringLiteral(":path"), copy.path);
                query.exec();
            }
        }
    }

    if (alive.size() != copies.size() && !key.usesDatabase()) {
        updateFilePlan(key.comicPath, [&alive](StoredPlan &target) {
            target.copies = alive;
        });
    }
    return alive;
}

bool PlanStore::addCopy(const PlanKey &key, const SavedCopy &copy)
{
    if (key.comicPath.isEmpty() || copy.path.isEmpty()) {
        return false;
    }

    if (key.usesDatabase()) {
        if (addCopyToDatabase(key, copy)) {
            // Same as save(): another copy may exist in the file alone, and the file is about
            // to go because the database already knows this one.
            rescueFileCopies(key);
            return true;
        }
    }

    return updateFilePlan(key.comicPath, [&copy](StoredPlan &target) {
        for (SavedCopy &existing : target.copies) {
            if (existing.path == copy.path) {
                existing = copy;
                return;
            }
        }
        target.copies.append(copy);
    });
}

void PlanStore::pruneMissing()
{
    const QDir dir(directory());
    if (!dir.exists()) {
        return;
    }

    for (const QFileInfo &info : dir.entryInfoList({ QStringLiteral("*.json") }, QDir::Files)) {
        const QJsonObject root = readJsonFile(info.absoluteFilePath());
        if (root.isEmpty()) {
            continue;
        }
        const QString path = root.value(QStringLiteral("path")).toString();
        if (path.isEmpty() || !QFileInfo::exists(path)) {
            QFile::remove(info.absoluteFilePath());
        }
    }
}

} // namespace PageEdit
} // namespace YACReader

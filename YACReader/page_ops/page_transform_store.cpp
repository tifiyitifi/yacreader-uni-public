#include "page_transform_store.h"

#include "yacreader_global.h"

#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>
#include <QSqlDatabase>
#include <QSqlError>
#include <QSqlQuery>
#include <QStandardPaths>
#include <QThread>
#include <QVariant>

#include <algorithm>

namespace YACReader {
namespace PageOps {
namespace {

constexpr int kFormatVersion = 1;
QString directoryOverride;

QString canonicalPath(const QString &comicPath)
{
    return QDir::cleanPath(QFileInfo(comicPath).absoluteFilePath());
}

QString fileKeyFor(const QString &comicPath)
{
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
    return QDir(QDir(PageTransformStore::directory()).filePath(QStringLiteral("page_transforms")))
            .filePath(fileKeyFor(comicPath) + QStringLiteral(".json"));
}

QString connectionNameFor(const QString &databasePath)
{
    return databasePath + QStringLiteral(":pagetransform:") +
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
    bool hasTable() const
    {
        if (!opened) {
            return false;
        }
        QSqlQuery query(db);
        query.prepare(QStringLiteral("SELECT name FROM sqlite_master WHERE type='table' AND name=:name"));
        query.bindValue(QStringLiteral(":name"), QStringLiteral("page_transform"));
        return query.exec() && query.next();
    }

private:
    QString path;
    QString name;
    QSqlDatabase db;
    bool opened = false;
};

QHash<int, quint8> decodeFile(const QString &comicPath)
{
    QHash<int, quint8> transforms;
    QFile file(filePathFor(comicPath));
    if (!file.open(QIODevice::ReadOnly)) {
        return transforms;
    }
    const QJsonDocument document = QJsonDocument::fromJson(file.readAll());
    if (!document.isObject()) {
        return transforms;
    }
    const QJsonArray pages = document.object().value(QStringLiteral("transforms")).toArray();
    for (const QJsonValue &value : pages) {
        const QJsonObject entry = value.toObject();
        const int page = entry.value(QStringLiteral("page")).toInt(-1);
        const int transform = entry.value(QStringLiteral("transform")).toInt(0);
        // The file stores 1-based pages, the way the database and a reader count
        // them; the reader's map is 0-based.
        if (page > 0 && transform > 0) {
            transforms.insert(page - 1, quint8(transform & 7));
        }
    }
    return transforms;
}

bool writeFile(const QString &comicPath, const QHash<int, quint8> &transforms)
{
    QDir directory(QDir(PageTransformStore::directory()).filePath(QStringLiteral("page_transforms")));
    if (!directory.exists() && !directory.mkpath(QStringLiteral("."))) {
        return false;
    }

    QList<int> pages = transforms.keys();
    std::sort(pages.begin(), pages.end());
    QJsonArray array;
    for (int page : pages) {
        const int transform = int(transforms.value(page)) & 7;
        if (page < 0 || transform == 0) {
            continue;
        }
        QJsonObject entry;
        entry.insert(QStringLiteral("page"), page + 1);
        entry.insert(QStringLiteral("transform"), transform);
        array.append(entry);
    }

    QJsonObject root;
    root.insert(QStringLiteral("version"), kFormatVersion);
    root.insert(QStringLiteral("transforms"), array);

    QSaveFile file(filePathFor(comicPath));
    if (!file.open(QIODevice::WriteOnly)) {
        return false;
    }
    file.write(QJsonDocument(root).toJson(QJsonDocument::Compact));
    return file.commit();
}

QHash<int, quint8> loadFromDatabase(const PageTransformKey &key)
{
    QHash<int, quint8> transforms;
    Database database(key.libraryRoot);
    if (!database.isOpen() || !database.hasTable()) {
        return transforms;
    }
    QSqlQuery query(database.handle());
    query.prepare(QStringLiteral("SELECT page, transform FROM page_transform WHERE comic_info_id = :id"));
    query.bindValue(QStringLiteral(":id"), key.comicInfoId);
    if (!query.exec()) {
        return transforms;
    }
    while (query.next()) {
        const int page = query.value(0).toInt();
        const int transform = query.value(1).toInt();
        if (page > 0 && transform > 0) {
            transforms.insert(page - 1, quint8(transform & 7));
        }
    }
    return transforms;
}

bool saveToDatabase(const PageTransformKey &key, const QHash<int, quint8> &transforms)
{
    Database database(key.libraryRoot);
    if (!database.isOpen() || !database.hasTable()) {
        return false;
    }
    if (!database.handle().transaction()) {
        return false;
    }

    QSqlQuery remove(database.handle());
    remove.prepare(QStringLiteral("DELETE FROM page_transform WHERE comic_info_id = :id"));
    remove.bindValue(QStringLiteral(":id"), key.comicInfoId);
    if (!remove.exec()) {
        database.handle().rollback();
        return false;
    }

    for (auto it = transforms.constBegin(); it != transforms.constEnd(); ++it) {
        const int transform = int(it.value()) & 7;
        if (it.key() < 0 || transform == 0) {
            continue;
        }
        QSqlQuery insert(database.handle());
        insert.prepare(QStringLiteral("INSERT INTO page_transform (comic_info_id, page, transform) "
                                      "VALUES (:id, :page, :transform)"));
        insert.bindValue(QStringLiteral(":id"), key.comicInfoId);
        insert.bindValue(QStringLiteral(":page"), it.key() + 1);
        insert.bindValue(QStringLiteral(":transform"), transform);
        if (!insert.exec()) {
            database.handle().rollback();
            return false;
        }
    }
    return database.handle().commit();
}

} // namespace

QString PageTransformStore::directory()
{
    if (!directoryOverride.isEmpty()) {
        return directoryOverride;
    }
    return QDir(QStandardPaths::writableLocation(QStandardPaths::AppDataLocation)).filePath(QStringLiteral("page_ops"));
}

void PageTransformStore::setDirectoryForTesting(const QString &directory)
{
    directoryOverride = directory;
}

void PageTransformStore::clearDirectoryOverride()
{
    directoryOverride.clear();
}

QHash<int, quint8> PageTransformStore::load(const PageTransformKey &key)
{
    if (key.comicPath.isEmpty()) {
        return { };
    }

    // A file left behind is the newest write: it was written because the
    // database could not take it. It wins, and moves in now.
    QHash<int, quint8> fromFile = decodeFile(key.comicPath);
    if (!fromFile.isEmpty()) {
        if (key.usesDatabase() && saveToDatabase(key, fromFile)) {
            QFile::remove(filePathFor(key.comicPath));
        }
        return fromFile;
    }
    if (key.usesDatabase()) {
        return loadFromDatabase(key);
    }
    return { };
}

bool PageTransformStore::save(const PageTransformKey &key, const QHash<int, quint8> &transforms)
{
    if (key.comicPath.isEmpty()) {
        return false;
    }
    if (key.usesDatabase() && saveToDatabase(key, transforms)) {
        QFile::remove(filePathFor(key.comicPath));
        return true;
    }
    return writeFile(key.comicPath, transforms);
}

void PageTransformStore::clear(const PageTransformKey &key)
{
    save(key, { });
}

} // namespace PageOps
} // namespace YACReader

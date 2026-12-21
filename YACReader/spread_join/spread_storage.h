#ifndef SPREAD_STORAGE_H
#define SPREAD_STORAGE_H

#include "yacreader_global.h"

#include <QFileInfo>
#include <QSqlDatabase>
#include <QSqlQuery>
#include <QString>
#include <QThread>

// spread-join: the little bit of database access the two spread stores share.
// The connection is opened for one call and named after the database and the
// thread, so the reader and the library never share one, the same rule the
// webtoon and page-ops stores follow.
namespace SpreadJoin {
namespace detail {

class Database
{
public:
    explicit Database(const QString &libraryRoot)
        : path(YACReader::LibraryPaths::libraryDatabasePath(libraryRoot))
    {
        if (path.isEmpty() || !QFileInfo::exists(path)) {
            return;
        }
        name = path + QStringLiteral(":spread:") +
                QString::number(reinterpret_cast<quintptr>(QThread::currentThread()), 16);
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

    bool hasTable(const QString &table) const
    {
        if (!opened) {
            return false;
        }
        QSqlQuery query(db);
        query.prepare(QStringLiteral("SELECT name FROM sqlite_master WHERE type='table' AND name=:name"));
        query.bindValue(QStringLiteral(":name"), table);
        return query.exec() && query.next();
    }

private:
    QString path;
    QString name;
    QSqlDatabase db;
    bool opened = false;
};

} // namespace detail
} // namespace SpreadJoin

#endif // SPREAD_STORAGE_H

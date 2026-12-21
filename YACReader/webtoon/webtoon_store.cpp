#include "webtoon_store.h"

#include "yacreader_global.h"

#include <QDataStream>
#include <QDateTime>
#include <QFileInfo>
#include <QSqlDatabase>
#include <QSqlError>
#include <QSqlQuery>
#include <QThread>
#include <QVariant>

#include <cstdint>

namespace WebtoonStore {
namespace {

QString connectionNameFor(const QString &databasePath)
{
    // Connections are named after the database and the thread, so the reader and
    // the library never share one.
    return databasePath + QStringLiteral(":webtoon:") +
            QString::number(reinterpret_cast<quintptr>(QThread::currentThread()), 16);
}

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

private:
    QString path;
    QString name;
    QSqlDatabase db;
    bool opened = false;
};

QByteArray encodeSizes(const QVector<QSize> &sizes)
{
    QByteArray data;
    QDataStream stream(&data, QIODevice::WriteOnly);
    stream.setVersion(QDataStream::Qt_6_0);
    stream << quint32(sizes.size());
    for (const QSize &size : sizes) {
        stream << qint32(size.width()) << qint32(size.height());
    }
    return data;
}

QVector<QSize> decodeSizes(const QByteArray &data)
{
    QVector<QSize> sizes;
    QDataStream stream(data);
    stream.setVersion(QDataStream::Qt_6_0);
    quint32 count = 0;
    stream >> count;
    if (stream.status() != QDataStream::Ok || count > 200000) {
        return sizes;
    }
    sizes.reserve(int(count));
    for (quint32 index = 0; index < count; ++index) {
        qint32 width = 0;
        qint32 height = 0;
        stream >> width >> height;
        if (stream.status() != QDataStream::Ok) {
            return QVector<QSize>();
        }
        sizes.append((width > 0 && height > 0) ? QSize(width, height) : QSize());
    }
    return sizes;
}

QByteArray encodeJoins(const QVector<qint8> &joins)
{
    QByteArray data;
    QDataStream stream(&data, QIODevice::WriteOnly);
    stream.setVersion(QDataStream::Qt_6_0);
    stream << quint32(joins.size());
    for (const qint8 join : joins) {
        stream << join;
    }
    return data;
}

QVector<qint8> decodeJoins(const QByteArray &data)
{
    QVector<qint8> joins;
    if (data.isEmpty()) {
        return joins;
    }

    QDataStream stream(data);
    stream.setVersion(QDataStream::Qt_6_0);
    quint32 count = 0;
    stream >> count;
    if (stream.status() != QDataStream::Ok || count > 200000) {
        return joins;
    }
    joins.reserve(int(count));
    for (quint32 index = 0; index < count; ++index) {
        qint8 join = -1;
        stream >> join;
        if (stream.status() != QDataStream::Ok) {
            return QVector<qint8>();
        }
        joins.append(join);
    }
    return joins;
}

bool tableExists(QSqlDatabase &db, const QString &table)
{
    QSqlQuery query(db);
    query.prepare(QStringLiteral("SELECT name FROM sqlite_master WHERE type='table' AND name=:table"));
    query.bindValue(QStringLiteral(":table"), table);
    return query.exec() && query.next();
}

// The reader can open a comic of a library the manager has not upgraded yet.
// Saving the measurement still works there, it only leaves the seams out.
bool tableHasColumn(QSqlDatabase &db, const QString &column)
{
    QSqlQuery query(db);
    if (!query.exec(QStringLiteral("SELECT name FROM pragma_table_info('webtoon_state')"))) {
        return false;
    }
    while (query.next()) {
        if (query.value(0).toString() == column) {
            return true;
        }
    }
    return false;
}

} // namespace

Webtoon::State load(const QString &libraryRoot, qint64 comicInfoId)
{
    Webtoon::State state;
    if (comicInfoId <= 0) {
        return state;
    }

    Database database(libraryRoot);
    if (!database.isOpen() || !tableExists(database.handle(), QStringLiteral("webtoon_state"))) {
        return state;
    }

    QSqlQuery query(database.handle());
    QStringList columns { "decided", "is_webtoon", "complete", "aspect", "page_sizes" };
    const bool withJoins = tableHasColumn(database.handle(), QStringLiteral("page_joins"));
    const bool withContent = tableHasColumn(database.handle(), QStringLiteral("page_content"));
    const bool withRotations = tableHasColumn(database.handle(), QStringLiteral("rotated_points"));
    const bool withForcedSplits = tableHasColumn(database.handle(), QStringLiteral("forced_splits"));
    const bool withAnalysisVersion = tableHasColumn(database.handle(), QStringLiteral("analysis_version"));
    const bool withBackground = tableHasColumn(database.handle(), QStringLiteral("background_palette"));
    const bool withUserCuts = tableHasColumn(database.handle(), QStringLiteral("user_cuts"));
    if (withJoins) {
        columns << "page_joins";
    }
    if (withContent) {
        columns << "page_content";
    }
    if (withRotations) {
        columns << "rotated_points";
    }
    if (withForcedSplits) {
        columns << "forced_splits";
    }
    if (withBackground) {
        columns << "background_palette";
    }
    if (withAnalysisVersion) {
        columns << "analysis_version";
    }
    if (withUserCuts) {
        columns << "user_cuts";
    }

    query.prepare("SELECT " + columns.join(", ") + " FROM webtoon_state WHERE comic_info_id = :id");
    query.bindValue(QStringLiteral(":id"), comicInfoId);
    if (!query.exec() || !query.next()) {
        return state;
    }

    state.decided = query.value(0).toInt() != 0;
    state.webtoon = query.value(1).toInt() != 0;
    state.complete = query.value(2).toInt() != 0;
    state.aspect = query.value(3).toDouble();
    state.sizes = decodeSizes(query.value(4).toByteArray());

    int index = 5;
    if (withJoins) {
        state.joins = decodeJoins(query.value(index++).toByteArray());
    }
    if (withContent) {
        // The content measurement is written after the sizes; decoding it needs
        // them only for the page count, which the blob carries itself.
        Webtoon::decodeContent(query.value(index++).toByteArray(), &state);
    }
    if (withRotations) {
        state.rotations = Webtoon::decodeTransforms(query.value(index++).toByteArray());
    }
    if (withForcedSplits) {
        state.forcedSplits = Webtoon::decodeForcedSplits(query.value(index++).toByteArray());
    }
    if (withBackground) {
        Webtoon::decodeBackground(query.value(index++).toByteArray(), &state);
    }
    if (withAnalysisVersion) {
        state.analysisVersion = query.value(index++).toInt();
    }
    if (withUserCuts) {
        const Webtoon::UserMarksDecode decoded = Webtoon::decodeUserMarks(query.value(index++).toByteArray());
        state.userMarks = decoded.marks;
    }
    return state;
}

bool save(const QString &libraryRoot, qint64 comicInfoId, const Webtoon::State &state)
{
    if (comicInfoId <= 0) {
        return false;
    }

    Database database(libraryRoot);
    if (!database.isOpen() || !tableExists(database.handle(), QStringLiteral("webtoon_state"))) {
        return false;
    }

    QSqlQuery query(database.handle());
    const bool withJoins = tableHasColumn(database.handle(), QStringLiteral("page_joins"));
    const bool withContent = tableHasColumn(database.handle(), QStringLiteral("page_content"));
    const bool withRotations = tableHasColumn(database.handle(), QStringLiteral("rotated_points"));
    const bool withForcedSplits = tableHasColumn(database.handle(), QStringLiteral("forced_splits"));
    const bool withAnalysisVersion = tableHasColumn(database.handle(), QStringLiteral("analysis_version"));
    const bool withBackground = tableHasColumn(database.handle(), QStringLiteral("background_palette"));
    const bool withUserCuts = tableHasColumn(database.handle(), QStringLiteral("user_cuts"));

    QStringList columns { "comic_info_id", "decided", "is_webtoon", "complete", "aspect", "page_sizes" };
    QStringList values { ":id", ":decided", ":webtoon", ":complete", ":aspect", ":sizes" };
    QStringList updates {
        "decided = :decided", "is_webtoon = :webtoon", "complete = :complete", "aspect = :aspect",
        "page_sizes = :sizes"
    };
    if (withJoins) {
        columns << "page_joins";
        values << ":joins";
        updates << "page_joins = :joins";
    }
    if (withContent) {
        columns << "page_content";
        values << ":content";
        updates << "page_content = :content";
    }
    if (withRotations) {
        columns << "rotated_points";
        values << ":rotations";
        updates << "rotated_points = :rotations";
    }
    if (withForcedSplits) {
        columns << "forced_splits";
        values << ":splits";
        updates << "forced_splits = :splits";
    }
    if (withBackground) {
        columns << "background_palette";
        values << ":background";
        updates << "background_palette = :background";
    }
    if (withAnalysisVersion) {
        columns << "analysis_version";
        values << ":analysis";
        updates << "analysis_version = :analysis";
    }
    if (withUserCuts) {
        columns << "user_cuts";
        values << ":userCuts";
        updates << "user_cuts = :userCuts";
    }
    columns << "updated";
    values << ":updated";
    updates << "updated = :updated";

    query.prepare("INSERT INTO webtoon_state (" + columns.join(", ") + ") VALUES (" + values.join(", ") +
                  ") ON CONFLICT(comic_info_id) DO UPDATE SET " + updates.join(", "));
    query.bindValue(QStringLiteral(":id"), comicInfoId);
    query.bindValue(QStringLiteral(":decided"), state.decided ? 1 : 0);
    query.bindValue(QStringLiteral(":webtoon"), state.webtoon ? 1 : 0);
    query.bindValue(QStringLiteral(":complete"), state.complete ? 1 : 0);
    query.bindValue(QStringLiteral(":aspect"), state.aspect);
    query.bindValue(QStringLiteral(":sizes"), encodeSizes(state.sizes));
    if (withJoins) {
        query.bindValue(QStringLiteral(":joins"), encodeJoins(state.joins));
    }
    if (withContent) {
        query.bindValue(QStringLiteral(":content"), Webtoon::encodeContent(state));
    }
    if (withRotations) {
        query.bindValue(QStringLiteral(":rotations"), Webtoon::encodeTransforms(state.rotations));
    }
    if (withForcedSplits) {
        query.bindValue(QStringLiteral(":splits"), Webtoon::encodeForcedSplits(state.forcedSplits));
    }
    if (withBackground) {
        query.bindValue(QStringLiteral(":background"), Webtoon::encodeBackground(state));
    }
    if (withAnalysisVersion) {
        query.bindValue(QStringLiteral(":analysis"), state.analysisVersion);
    }
    if (withUserCuts) {
        query.bindValue(QStringLiteral(":userCuts"), Webtoon::encodeUserMarks(state.userMarks));
    }
    query.bindValue(QStringLiteral(":updated"), QDateTime::currentSecsSinceEpoch());
    return query.exec();
}

bool savePosition(const QString &libraryRoot, qint64 comicInfoId, const Webtoon::ReadingPosition &position)
{
    if (comicInfoId <= 0 || !position.isValid()) {
        return false;
    }

    Database database(libraryRoot);
    if (!database.isOpen() || !tableExists(database.handle(), QStringLiteral("webtoon_position"))) {
        return false;
    }

    QSqlQuery query(database.handle());
    query.prepare(QStringLiteral("INSERT INTO webtoon_position "
                                 "(comic_info_id, source_page, slice_index, virtual_page, analysis_version, slicing_version, updated) "
                                 "VALUES (:id, :source, :slice, :virtual, :analysis, :slicing, :updated) "
                                 "ON CONFLICT(comic_info_id) DO UPDATE SET "
                                 "source_page = :source, slice_index = :slice, virtual_page = :virtual, "
                                 "analysis_version = :analysis, slicing_version = :slicing, updated = :updated"));
    query.bindValue(QStringLiteral(":id"), comicInfoId);
    query.bindValue(QStringLiteral(":source"), position.sourcePage);
    query.bindValue(QStringLiteral(":slice"), position.sliceIndex);
    query.bindValue(QStringLiteral(":virtual"), position.virtualPage);
    query.bindValue(QStringLiteral(":analysis"), position.analysisVersion);
    query.bindValue(QStringLiteral(":slicing"), position.slicingVersion);
    query.bindValue(QStringLiteral(":updated"), QDateTime::currentSecsSinceEpoch());
    return query.exec();
}

bool loadPosition(const QString &libraryRoot, qint64 comicInfoId, Webtoon::ReadingPosition *position)
{
    if (position != nullptr) {
        *position = Webtoon::ReadingPosition();
    }
    if (comicInfoId <= 0 || position == nullptr) {
        return false;
    }

    Database database(libraryRoot);
    if (!database.isOpen() || !tableExists(database.handle(), QStringLiteral("webtoon_position"))) {
        return false;
    }

    QSqlQuery query(database.handle());
    query.prepare(QStringLiteral("SELECT source_page, slice_index, virtual_page, analysis_version, slicing_version "
                                 "FROM webtoon_position WHERE comic_info_id = :id"));
    query.bindValue(QStringLiteral(":id"), comicInfoId);
    if (!query.exec() || !query.next()) {
        return false;
    }

    Webtoon::ReadingPosition loaded;
    loaded.sourcePage = query.value(0).toInt();
    loaded.sliceIndex = query.value(1).toInt();
    loaded.virtualPage = query.value(2).toInt();
    loaded.analysisVersion = query.value(3).toInt();
    loaded.slicingVersion = query.value(4).toInt();
    if (!loaded.isValid()) {
        return false;
    }
    *position = loaded;
    return true;
}

void clearPosition(const QString &libraryRoot, qint64 comicInfoId)
{
    if (comicInfoId <= 0) {
        return;
    }

    Database database(libraryRoot);
    if (!database.isOpen() || !tableExists(database.handle(), QStringLiteral("webtoon_position"))) {
        return;
    }

    QSqlQuery query(database.handle());
    query.prepare(QStringLiteral("DELETE FROM webtoon_position WHERE comic_info_id = :id"));
    query.bindValue(QStringLiteral(":id"), comicInfoId);
    query.exec();
}

void clear(const QString &libraryRoot, qint64 comicInfoId)
{
    if (comicInfoId <= 0) {
        return;
    }

    Database database(libraryRoot);
    if (!database.isOpen() || !tableExists(database.handle(), QStringLiteral("webtoon_state"))) {
        return;
    }

    QSqlQuery query(database.handle());
    query.prepare(QStringLiteral("DELETE FROM webtoon_state WHERE comic_info_id = :id"));
    query.bindValue(QStringLiteral(":id"), comicInfoId);
    query.exec();

    if (tableExists(database.handle(), QStringLiteral("webtoon_position"))) {
        QSqlQuery position(database.handle());
        position.prepare(QStringLiteral("DELETE FROM webtoon_position WHERE comic_info_id = :id"));
        position.bindValue(QStringLiteral(":id"), comicInfoId);
        position.exec();
    }
}

} // namespace WebtoonStore

#include "unified_library_sources.h"

#include "QsLog.h"
#include "comic_deletion.h"
#include "data_base_management.h"
#include "db_helper.h"
#include "table_projection.h"
#include "yacreader_global.h"
#include "yacreader_libraries.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QSet>
#include <QSqlDatabase>
#include <QSqlError>
#include <QSqlQuery>
#include <QSqlRecord>
#include <QThread>

#include <atomic>
#include <filesystem>
#include <utility>

namespace UnifiedLibrary {

namespace {

// The real path of a file, with every link and junction resolved. Empty when the path does
// not exist or cannot be read. `QFileInfo::canonicalFilePath()` does not follow a Windows
// junction, and a junction is how a folder under the trash is made to hold a folder outside.
QString realFilePath(const QString &path)
{
    std::error_code error;
    const auto resolved = std::filesystem::canonical(std::filesystem::path(path.toStdWString()), error);
    if (error)
        return { };
    return QDir::cleanPath(QString::fromStdWString(resolved.wstring()));
}

// Old SQLite builds cap the number of bound variables at 999. A page holds 500 rows, so
// this only matters when a caller asks for a whole library, but the split is free.
constexpr qsizetype MaxIdsPerQuery = 900;

QString placeholders(qsizetype count)
{
    QStringList list;
    list.reserve(count);
    for (qsizetype index = 0; index < count; ++index)
        list.append(QStringLiteral("?"));
    return list.join(QLatin1Char(','));
}

// Opens one library for the duration of a call and closes it again, so a page load never
// leaves a connection behind. DataBaseManagement names connections by path and thread,
// which is what the rest of the app relies on.
class LibraryConnection
{
public:
    explicit LibraryConnection(const LibraryRef &library, int busyTimeoutMs = DefaultBusyTimeoutMs)
        : db(openLibraryDatabase(library, busyTimeoutMs))
    {
        if (db.isOpen())
            connectionName = db.connectionName();
    }

    ~LibraryConnection()
    {
        if (!connectionName.isEmpty()) {
            db.close();
            db = QSqlDatabase();
            QSqlDatabase::removeDatabase(connectionName);
        }
    }

    LibraryConnection(const LibraryConnection &) = delete;
    LibraryConnection &operator=(const LibraryConnection &) = delete;

    bool isOpen() const { return db.isOpen(); }
    QSqlDatabase &database() { return db; }

private:
    QSqlDatabase db;
    QString connectionName;
};

}

QSqlDatabase openLibraryDatabase(const LibraryRef &library, int busyTimeoutMs)
{
    const auto databasePath = QDir::cleanPath(QDir(library.dataPath).filePath(QStringLiteral("library.ydb")));
    if (!QFile::exists(databasePath))
        return { };

    // One connection per call, never shared: a page load must not close a connection the rest of
    // the window holds.
    static std::atomic<quint64> nextConnection { 0 };
    const auto threadId = QString::number(reinterpret_cast<quintptr>(QThread::currentThreadId()), 16);
    const auto connectionName = QStringLiteral("%1#read%2_%3")
                                        .arg(databasePath, threadId)
                                        .arg(nextConnection.fetch_add(1));

    auto database = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), connectionName);
    database.setConnectOptions(QStringLiteral("QSQLITE_BUSY_TIMEOUT=%1").arg(busyTimeoutMs));
    database.setDatabaseName(databasePath);
    if (!database.open()) {
        const auto error = database.lastError().text();
        database = QSqlDatabase();
        QSqlDatabase::removeDatabase(connectionName);
        QLOG_ERROR() << "unified library: could not open" << databasePath << error;
        return { };
    }

    QSqlQuery pragmaForeignKeys(database);
    if (!pragmaForeignKeys.exec(QStringLiteral("PRAGMA foreign_keys = ON")))
        QLOG_ERROR() << "unified library: could not enable foreign keys for" << databasePath;

    return database;
}

QList<LibraryRef> libraryRefs(Content content)
{
    const auto sorted = DBHelper::getLibraries().sortedLibraries();

    QList<LibraryRef> refs;
    refs.reserve(sorted.size());
    for (const auto &library : sorted) {
        LibraryRef ref;
        ref.id = library.getId();
        ref.legacyId = static_cast<qulonglong>(library.getLegacyId());
        ref.name = library.getName();
        ref.path = library.getPath();
        ref.dataPath = YACReader::LibraryPaths::libraryDataPath(ref.path);
        ref.content = content;
        refs.append(std::move(ref));
    }
    return refs;
}

QString trashComicPath(const LibraryRef &library, const QString &storedPath)
{
    if (storedPath.isEmpty())
        return { };

    const auto removedFolder = QDir::cleanPath(YACReader::LibraryPaths::trashFolderPathFromDataPath(library.dataPath));

    // The column is stored with a leading '/', so appending it to the root makes it relative
    // to the root again.
    const auto absolute = QDir::cleanPath(library.path + QLatin1Char('/') + storedPath);
    if (absolute != removedFolder && !absolute.startsWith(removedFolder + QLatin1Char('/')))
        return { };

    // The text can stay inside the trash while the file it names is somewhere else: a link
    // under the trash folder resolves to its target. Compare the two real paths, so a row
    // cannot make the page show, reveal or open a file of the library or another folder.
    // A path that does not exist has no real form; `trashComicExists()` answers false for
    // it anyway, so the text check above is the most a caller can use there.
    const auto canonicalTrash = realFilePath(removedFolder);
    const auto canonicalPath = realFilePath(absolute);
    if (!canonicalTrash.isEmpty() && !canonicalPath.isEmpty() && canonicalPath != canonicalTrash && !canonicalPath.startsWith(canonicalTrash + QLatin1Char('/')))
        return { };

    return absolute;
}

bool trashComicExists(const LibraryRef &library, const QString &storedPath)
{
    const auto path = trashComicPath(library, storedPath);
    return !path.isEmpty() && QFileInfo::exists(path);
}

QList<ComicRow> loadRows(const QList<LibraryRef> &libraries, const QList<RowRef> &rows)
{
    // One query per library instead of one per row: a page is usually spread over a few
    // libraries, not over hundreds of them.
    QHash<quint32, QList<qint64>> comicIds;
    QHash<quint32, QList<RowRef>> placeholderRows;
    for (const auto &row : rows) {
        if (row.libraryIndex >= static_cast<quint32>(libraries.size()))
            continue;

        if (row.kind == RowKind::Comic)
            comicIds[row.libraryIndex].append(row.comicId);
        else
            placeholderRows[row.libraryIndex].append(row);
    }

    QHash<quint32, QHash<qint64, ComicDB>> comicsByLibrary;
    QHash<quint32, QHash<qint64, QString>> originalPathsByLibrary;
    QHash<quint32, QHash<QPair<quint64, qint64>, Placeholder>> placeholdersByLibrary;

    const auto librariesToRead = [&] {
        QSet<quint32> indexes;
        for (auto it = comicIds.cbegin(); it != comicIds.cend(); ++it)
            indexes.insert(it.key());
        for (auto it = placeholderRows.cbegin(); it != placeholderRows.cend(); ++it)
            indexes.insert(it.key());
        return indexes;
    }();

    for (const auto libraryIndex : librariesToRead) {
        const auto &library = libraries.at(libraryIndex);
        LibraryConnection connection(library);
        if (!connection.isOpen())
            continue;

        const auto comicIdsHere = comicIds.value(libraryIndex);
        if (!comicIdsHere.isEmpty()) {
            auto &comics = comicsByLibrary[libraryIndex];
            auto &originalPaths = originalPathsByLibrary[libraryIndex];
            for (qsizetype start = 0; start < comicIdsHere.size(); start += MaxIdsPerQuery) {
                const auto chunk = comicIdsHere.mid(start, MaxIdsPerQuery);

                QSqlQuery query(connection.database());
                query.setForwardOnly(true);
                if (library.content == Content::Trash) {
                    query.prepare("SELECT rc.id, rc.originalPath, rc.storedPath, rc.originalName, rc.originalFolderId, " +
                                  TableProjection::selectList("ci", ComicInfo::columns()) +
                                  ", f.path AS restoreFolderPath"
                                  " FROM trash_comic rc INNER JOIN comic_info ci ON (ci.id = rc.comicInfoId)"
                                  " LEFT JOIN folder f ON (f.id = rc.originalFolderId)"
                                  " WHERE rc.id IN (" +
                                  placeholders(chunk.size()) + ")");
                } else {
                    query.prepare("SELECT " + ComicDB::selectList("c", "ci") +
                                  " FROM comic c INNER JOIN comic_info ci ON (c.comicInfoId = ci.id)"
                                  " WHERE c.id IN (" +
                                  placeholders(chunk.size()) + ")");
                }
                for (const auto id : chunk)
                    query.addBindValue(id);

                if (!query.exec())
                    continue;

                if (library.content == Content::Trash) {
                    const auto infoIndexes = TableProjection::columnIndexes(query.record(), "ci", ComicInfo::columns());
                    const auto restoreFolderIndex = query.record().indexOf(QStringLiteral("restoreFolderPath"));
                    while (query.next()) {
                        const auto storedPath = query.value(2).toString();
                        // A row whose file left `trash` by hand is not a page row.
                        if (!trashComicExists(library, storedPath))
                            continue;

                        ComicDB comic;
                        comic.info = ComicInfo::fromQuery(query, infoIndexes);
                        const auto trashId = query.value(0).toLongLong();
                        comic.file.id = ComicId(trashId);
                        comic.file.path = storedPath;
                        comic.file.fileName = query.value(3).toString();
                        comic.file.folderId = FolderId(query.value(4).toULongLong());
                        // The page shows where the comic will be restored, not the path
                        // recorded at deletion time: a folder renamed while the comic waited
                        // already points somewhere else.
                        originalPaths.insert(trashId, YACReader::trashRestorePath(query.value(restoreFolderIndex).toString(), query.value(1).toString(), query.value(3).toString()));
                        comics.insert(trashId, std::move(comic));
                    }
                    continue;
                }

                const auto indexes = ComicDB::columnIndexes(query.record(), "c", "ci");
                while (query.next()) {
                    auto comic = ComicDB::fromQuery(query, indexes);
                    comics.insert(static_cast<qint64>(comic.file.id.value()), std::move(comic));
                }
            }
        }

        const auto placeholderRowsHere = placeholderRows.value(libraryIndex);
        if (placeholderRowsHere.isEmpty())
            continue;

        auto &foundPlaceholders = placeholdersByLibrary[libraryIndex];
        QList<qint64> ids;
        ids.reserve(placeholderRowsHere.size());
        for (const auto &row : placeholderRowsHere) {
            if (!ids.contains(row.comicId))
                ids.append(row.comicId);
        }

        for (qsizetype start = 0; start < ids.size(); start += MaxIdsPerQuery) {
            const auto chunk = ids.mid(start, MaxIdsPerQuery);

            QSqlQuery query(connection.database());
            query.setForwardOnly(true);
            query.prepare("SELECT " + TableProjection::selectList("p", Placeholder::columns()) +
                          ", fp.folder_id AS folder_id"
                          " FROM placeholder p INNER JOIN folder_placeholder fp ON (fp.placeholder_id = p.id)"
                          " WHERE p.id IN (" +
                          placeholders(chunk.size()) + ")");
            for (const auto id : chunk)
                query.addBindValue(id);

            if (!query.exec())
                continue;

            const auto indexes = Placeholder::columnIndexes(query.record(), "p");
            const auto folderColumn = query.record().indexOf(QStringLiteral("folder_id"));
            while (query.next()) {
                auto placeholder = Placeholder::fromQuery(query, indexes);
                const auto key = qMakePair(query.value(folderColumn).toULongLong(),
                                           static_cast<qint64>(placeholder.id.value()));
                foundPlaceholders.insert(key, std::move(placeholder));
            }
        }
    }

    // Rebuild the requested order. A hash lookup per row also keeps the order correct when
    // two libraries happen to use the same comic id.
    QList<ComicRow> result;
    result.reserve(rows.size());
    for (const auto &row : rows) {
        if (row.kind == RowKind::Placeholder) {
            const auto library = placeholdersByLibrary.constFind(row.libraryIndex);
            if (library == placeholdersByLibrary.cend())
                continue;

            const auto placeholder = library->constFind(qMakePair(row.folderId, row.comicId));
            if (placeholder == library->cend())
                continue;

            ComicRow loaded;
            loaded.row = row;
            loaded.placeholder = *placeholder;
            result.append(std::move(loaded));
            continue;
        }

        const auto library = comicsByLibrary.constFind(row.libraryIndex);
        if (library == comicsByLibrary.cend())
            continue;

        const auto comic = library->constFind(row.comicId);
        if (comic == library->cend())
            continue;

        const auto originalPaths = originalPathsByLibrary.constFind(row.libraryIndex);
        const auto originalPath = originalPaths == originalPathsByLibrary.cend()
                ? QString()
                : originalPaths->value(row.comicId);
        result.append(ComicRow { row, *comic, std::nullopt, originalPath });
    }
    return result;
}

}

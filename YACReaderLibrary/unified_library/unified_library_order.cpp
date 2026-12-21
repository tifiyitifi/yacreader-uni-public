#include "unified_library_order.h"

#include "comic_deletion.h"
#include "data_base_management.h"
#include "qnaturalsorting.h"
#include "unified_library_sources.h"

#include <QDir>
#include <QHash>
#include <QRandomGenerator>
#include <QSqlDatabase>
#include <QSqlQuery>
#include <QtConcurrent>
#include <queue>

#include <algorithm>
#include <filesystem>
#include <utility>
#include <vector>

namespace UnifiedLibrary {

namespace {

int sign(int order)
{
    return order < 0 ? -1 : (order > 0 ? 1 : 0);
}

// The same rule ComicItems uses: an empty text goes first when `emptyFirst`, else last.
int compareNatural(const QString &left, const QString &right, bool emptyFirst)
{
    if (left.isEmpty() != right.isEmpty())
        return left.isEmpty() == emptyFirst ? -1 : 1;
    return sign(naturalCompare(left, right, Qt::CaseInsensitive));
}

// Numbered comics come before unnumbered ones.
int compareNumbers(const std::optional<QString> &left, const std::optional<QString> &right)
{
    if (left && right)
        return sign(naturalCompare(*left, *right, Qt::CaseInsensitive));
    if (left.has_value() == right.has_value())
        return 0;
    return left ? -1 : 1;
}

// The most common non-empty value of `column` in each folder, ties broken by the text, which
// is what tracked_issues.cpp does to give an issue the metadata of its run.
void readDominantValues(QSqlDatabase &db, const QString &column, QHash<qulonglong, QString> &into)
{
    struct Best {
        qlonglong count = 0;
        QString text;
    };
    QHash<qulonglong, Best> best;

    QSqlQuery query(db);
    query.setForwardOnly(true);
    if (!query.exec(QStringLiteral("SELECT c.parentId, ci.%1, COUNT(*) FROM comic c "
                                   "INNER JOIN comic_info ci ON (c.comicInfoId = ci.id) "
                                   "WHERE TRIM(COALESCE(ci.%1, '')) <> '' "
                                   "GROUP BY c.parentId, ci.%1")
                            .arg(column)))
        return;

    while (query.next()) {
        const auto folderId = query.value(0).toULongLong();
        const auto text = query.value(1).toString();
        const auto count = query.value(2).toLongLong();

        auto &entry = best[folderId];
        if (count > entry.count || (count == entry.count && (entry.text.isEmpty() || text < entry.text)))
            entry = { count, text };
    }

    for (auto it = best.cbegin(); it != best.cend(); ++it)
        into.insert(it.key(), it.value().text);
}

}

namespace {

// The parts of a library the order is built from: the database and its WAL. SQLite may keep
// a write in the WAL without touching the main file, so both are read.
QString fileStamp(const QString &path)
{
    // The time is taken where the filesystem writes it, not through `QDateTime`, whose
    // milliseconds cannot tell apart two writes that land in the same millisecond with the
    // same size. NTFS and the Unix filesystems keep at least 100 ns, which is what this
    // stamp answers with.
    const std::filesystem::path native(path.toStdWString());
    std::error_code error;
    const auto modified = std::filesystem::last_write_time(native, error);
    if (error)
        return QStringLiteral("0:0");
    const auto size = std::filesystem::file_size(native, error);
    if (error)
        return QStringLiteral("0:0");

    return QStringLiteral("%1:%2").arg(static_cast<qint64>(modified.time_since_epoch().count())).arg(static_cast<qint64>(size));
}

}

QString libraryStamp(const LibraryRef &library)
{
    const auto database = QDir(library.dataPath).filePath(QStringLiteral("library.ydb"));
    return QStringLiteral("%1|%2|%3").arg(database, fileStamp(database), fileStamp(database + QStringLiteral("-wal")));
}

QStringList librariesStamp(const QList<LibraryRef> &libraries)
{
    QStringList stamps;
    stamps.reserve(libraries.size());
    for (const auto &library : libraries)
        stamps.append(libraryStamp(library));
    return stamps;
}

bool sortKeyLessThan(const SortKey &left, const SortKey &right)
{
    if (const auto order = compareNatural(left.series, right.series, false); order != 0)
        return order < 0;
    if (const auto order = compareNatural(left.volume, right.volume, true); order != 0)
        return order < 0;
    if (const auto order = compareNumbers(left.number, right.number); order != 0)
        return order < 0;
    if (const auto order = compareNatural(left.fileName, right.fileName, true); order != 0)
        return order < 0;
    if (left.libraryIndex != right.libraryIndex)
        return left.libraryIndex < right.libraryIndex;
    if (left.kind != right.kind)
        return left.kind < right.kind;
    if (left.folderId != right.folderId)
        return left.folderId < right.folderId;
    return left.comicId < right.comicId;
}

std::optional<RowRef> randomComicRow(const QList<RowRef> &rows, const RowRef &exclude, QRandomGenerator &generator)
{
    std::optional<RowRef> picked;
    int comics = 0;

    for (const auto &row : rows) {
        // a placeholder is an issue the library is still waiting for, not a file to open
        if (row.kind != RowKind::Comic)
            continue;
        // the identity of a row is its library and its comic id: the folder and the kind
        // of the caller's `exclude` are not the ones the order was built with
        if (row.libraryIndex == exclude.libraryIndex && row.comicId == exclude.comicId)
            continue;

        ++comics;
        // reservoir sampling: after n comics every one of them has had the same chance
        if (generator.bounded(comics) == 0)
            picked = row;
    }

    return picked;
}

SortKey sortKeyOf(const ComicDB &comic, quint32 libraryIndex)
{
    SortKey key;
    key.series = comic.info.series.toString().trimmed();
    key.volume = comic.info.volume.toString().trimmed();
    if (!comic.info.number.isNull())
        key.number = comic.info.number.toString();
    key.fileName = comic.file.fileName;
    key.libraryIndex = libraryIndex;
    key.comicId = static_cast<qint64>(comic.file.id.value());
    return key;
}

std::optional<QList<SortKey>> readSortKeys(const LibraryRef &library, quint32 libraryIndex,
                                           const std::atomic_bool *cancelled,
                                           QHash<qint64, QString> *trashDirectories)
{
    const bool removed = library.content == Content::Trash;
    // The trash keeps its stored path, its recorded path and the current path of the folder
    // it points at: the row is listed only while the file still waits in `trash`, and the
    // last two resolve the directory it will be restored into.
    const QString sql = removed
            ? QStringLiteral("SELECT rc.id, rc.originalName, ci.series, ci.volume, ci.number, rc.storedPath, rc.originalPath, f.path "
                             "FROM trash_comic rc INNER JOIN comic_info ci ON (ci.id = rc.comicInfoId) "
                             "LEFT JOIN folder f ON (f.id = rc.originalFolderId)")
            : QStringLiteral("SELECT c.id, c.fileName, ci.series, ci.volume, ci.number "
                             "FROM comic c INNER JOIN comic_info ci ON (c.comicInfoId = ci.id)");

    bool ok = false;
    // A cancelled read still has to leave the database scope before the connection can be
    // removed; an early return from inside it leaked one named connection per page change.
    bool stopped = false;
    QList<SortKey> keys;
    QString connectionName;
    {
        // A worker thread: waiting for a writer blocks no interface, and giving up after a
        // quarter of a second would drop the whole library from the order for a passing lock.
        QSqlDatabase db = openLibraryDatabase(library, WorkerBusyTimeoutMs);
        if (!db.isOpen())
            return std::nullopt;

        connectionName = db.connectionName();
        {
            QSqlQuery query(db);
            query.setForwardOnly(true);
            ok = query.exec(sql);
            while (ok && query.next()) {
                // The page this build is for may have been left while the library is read:
                // stop here, so a big library does not hold the next page back.
                if (cancelled != nullptr && cancelled->load()) {
                    stopped = true;
                    break;
                }

                if (removed && !trashComicExists(library, query.value(5).toString()))
                    continue;

                SortKey key;
                key.comicId = query.value(0).toLongLong();
                key.fileName = query.value(1).toString();
                key.series = query.value(2).toString().trimmed();
                key.volume = query.value(3).toString().trimmed();
                const auto number = query.value(4);
                if (!number.isNull())
                    key.number = number.toString();
                key.libraryIndex = libraryIndex;
                if (removed && trashDirectories != nullptr)
                    trashDirectories->insert(key.comicId, YACReader::trashRestoreDirectory(query.value(7).toString(), query.value(6).toString()));
                keys.append(std::move(key));
            }
        }

        // Placeholders are expected issues without a file. Their own metadata comes first,
        // and the most common series and volume of the folder fills the gaps, so that an
        // issue sits next to the run it belongs to instead of in a nameless bucket.
        if (ok && !stopped && !removed) {
            QHash<qulonglong, QString> dominantSeries;
            QHash<qulonglong, QString> dominantVolume;
            readDominantValues(db, QStringLiteral("series"), dominantSeries);
            readDominantValues(db, QStringLiteral("volume"), dominantVolume);

            QSqlQuery query(db);
            query.setForwardOnly(true);
            if (query.exec(QStringLiteral("SELECT p.id, fp.folder_id, p.series, p.volume, p.number "
                                          "FROM folder_placeholder fp "
                                          "INNER JOIN placeholder p ON (p.id = fp.placeholder_id)"))) {
                while (query.next()) {
                    if (cancelled != nullptr && cancelled->load()) {
                        stopped = true;
                        break;
                    }
                    SortKey key;
                    key.kind = RowKind::Placeholder;
                    key.comicId = query.value(0).toLongLong();
                    key.folderId = query.value(1).toULongLong();
                    key.series = query.value(2).toString().trimmed();
                    if (key.series.isEmpty())
                        key.series = dominantSeries.value(key.folderId);
                    key.volume = query.value(3).toString().trimmed();
                    if (key.volume.isEmpty())
                        key.volume = dominantVolume.value(key.folderId);

                    const auto number = query.value(4).toString().trimmed();
                    if (!number.isEmpty())
                        key.number = number;

                    key.libraryIndex = libraryIndex;
                    keys.append(std::move(key));
                }
            }
        }
        db.close();
    }
    if (!connectionName.isEmpty())
        QSqlDatabase::removeDatabase(connectionName);

    if (stopped || !ok)
        return std::nullopt;
    return keys;
}

OrderBuilder::Result OrderBuilder::build(const QList<LibraryRef> &libraries,
                                         const std::atomic_bool *cancelled,
                                         const std::function<void(int, int)> &onLibraryDone)
{
    Result result;

    // The libraries are independent databases, so they are read and sorted at the same time;
    // only the merge needs every list. The results keep the order of `libraries`, which is
    // what the row identities index into.
    struct ReadResult {
        QList<SortKey> keys;
        QHash<qint64, QString> trashDirectories;
    };

    std::atomic_int librariesDone { 0 };
    const auto readOne = [&](int index) -> std::optional<ReadResult> {
        if (cancelled != nullptr && cancelled->load())
            return std::nullopt;

        QHash<qint64, QString> trashDirectories;
        auto keys = readSortKeys(libraries.at(index), static_cast<quint32>(index), cancelled, &trashDirectories);
        if (!keys)
            return std::nullopt;

        std::sort(keys->begin(), keys->end(), sortKeyLessThan);

        if (onLibraryDone)
            onLibraryDone(++librariesDone, static_cast<int>(libraries.size()));

        return ReadResult { std::move(*keys), std::move(trashDirectories) };
    };

    QList<std::optional<ReadResult>> reads;
    const int libraryCount = static_cast<int>(libraries.size());
    if (libraryCount > 1) {
        QList<int> indexes;
        indexes.reserve(libraryCount);
        for (int index = 0; index < libraryCount; ++index)
            indexes.append(index);

        reads = QtConcurrent::blockingMapped(indexes, readOne);
    } else if (libraryCount == 1) {
        reads.append(readOne(0));
    }

    if (cancelled != nullptr && cancelled->load()) {
        result.cancelled = true;
        return result;
    }

    QList<QList<SortKey>> sorted;
    sorted.reserve(libraries.size());
    result.trashDirectories.reserve(libraries.size());
    qsizetype total = 0;

    for (qsizetype index = 0; index < reads.size(); ++index) {
        auto &read = reads[index];
        if (!read) {
            result.failedLibraries.append(libraries.at(index).name);
            sorted.append(QList<SortKey>());
            result.trashDirectories.append(QHash<qint64, QString>());
        } else {
            total += read->keys.size();
            sorted.append(std::move(read->keys));
            result.trashDirectories.append(std::move(read->trashDirectories));
        }
    }

    result.rows.reserve(total);

    struct Cursor {
        const QList<SortKey> *keys;
        qsizetype position;
    };
    // The priority queue is a max-heap, so the comparison is reversed: the smallest head wins.
    const auto later = [](const Cursor &left, const Cursor &right) {
        return sortKeyLessThan(right.keys->at(right.position), left.keys->at(left.position));
    };
    std::priority_queue<Cursor, std::vector<Cursor>, decltype(later)> heads(later);

    for (const auto &keys : std::as_const(sorted)) {
        if (!keys.isEmpty())
            heads.push({ &keys, 0 });
    }

    while (!heads.empty()) {
        if (cancelled != nullptr && cancelled->load()) {
            result.cancelled = true;
            result.rows.clear();
            return result;
        }

        const Cursor head = heads.top();
        heads.pop();

        const auto &key = head.keys->at(head.position);
        result.rows.append(RowRef { key.libraryIndex, key.comicId, key.folderId, key.kind });

        if (head.position + 1 < head.keys->size())
            heads.push({ head.keys, head.position + 1 });
    }

    return result;
}

}

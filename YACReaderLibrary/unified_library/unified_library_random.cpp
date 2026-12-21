#include "unified_library_random.h"

#include "QsLog.h"
#include "unified_library_sources.h"

#include <QDateTime>
#include <QSqlDatabase>
#include <QSqlError>
#include <QSqlQuery>

namespace UnifiedLibrary {

namespace {

QHash<qint64, RandomRowState> readStatesOf(const LibraryRef &library)
{
    QHash<qint64, RandomRowState> states;

    QSqlDatabase db = openLibraryDatabase(library, WorkerBusyTimeoutMs);
    if (!db.isOpen())
        return states;

    const QString connectionName = db.connectionName();
    const bool removed = library.content == Content::Trash;
    const QString sql = removed
            ? QStringLiteral("SELECT rc.id, ci.read, ci.hasBeenOpened, ci.currentPage, ci.numPages, ci.added "
                             "FROM trash_comic rc INNER JOIN comic_info ci ON (ci.id = rc.comicInfoId)")
            : QStringLiteral("SELECT c.id, ci.read, ci.hasBeenOpened, ci.currentPage, ci.numPages, ci.added "
                             "FROM comic c INNER JOIN comic_info ci ON (c.comicInfoId = ci.id)");

    {
        QSqlQuery query(db);
        query.setForwardOnly(true);
        if (query.exec(sql)) {
            while (query.next()) {
                const qint64 id = query.value(0).toLongLong();
                const bool read = query.value(1).toInt() != 0;
                const bool opened = query.value(2).toInt() != 0;
                const int currentPage = query.value(3).toInt();
                const int numPages = query.value(4).toInt();
                const qint64 added = query.value(5).toLongLong();
                states.insert(id, RandomRowState { YACReader::comicRandomState(read, opened, currentPage, numPages), added });
            }
        } else {
            QLOG_ERROR() << "unified library: could not read reading state for" << library.dataPath
                         << query.lastError().text();
        }
    }

    db.close();
    QSqlDatabase::removeDatabase(connectionName);
    return states;
}

}

std::optional<RowRef> randomComicRowWeighted(const RandomCandidate &candidate,
                                             const RandomStates &states,
                                             const YACReader::RandomComicHistory &history,
                                             const YACReader::RandomComicPreferences &preferences,
                                             qint64 now,
                                             QRandomGenerator &generator)
{
    const RowRef &exclude = candidate.exclude;
    const auto allowed = [&exclude](const RowRef &row) {
        // a placeholder is an issue the library is still waiting for, not a file to open
        if (row.kind != RowKind::Comic)
            return false;
        // compare identity by library and comic id only: the folder and kind of the caller's
        // `exclude` are not the ones the order was built with
        return !(row.libraryIndex == exclude.libraryIndex && row.comicId == exclude.comicId);
    };

    const auto weight = [&candidate, &states, &history, &preferences, now](const RowRef &row) {
        RandomRowState info;
        if (row.libraryIndex < static_cast<quint32>(states.size())) {
            const auto &statesForLibrary = states.at(row.libraryIndex);
            const auto it = statesForLibrary.constFind(row.comicId);
            if (it != statesForLibrary.constEnd())
                info = it.value();
        }
        double value = YACReader::randomComicWeight(info.state, preferences) * YACReader::randomUpdateMultiplier(info.added, now, preferences);
        if (row.libraryIndex < static_cast<quint32>(candidate.libraries.size())) {
            const qulonglong libraryId = candidate.libraries.at(row.libraryIndex).legacyId;
            value *= history.multiplier(YACReader::randomHistoryKeyForLibrary(libraryId, row.comicId), preferences);
        }
        return value;
    };

    return YACReader::pickWeightedRandom(candidate.rows, allowed, weight, preferences, generator);
}

RandomStates readStatesFor(const QList<LibraryRef> &libraries)
{
    RandomStates states;
    states.reserve(libraries.size());
    for (const auto &library : libraries)
        states.append(readStatesOf(library));
    return states;
}

std::optional<RowRef> pickRandomComic(const RandomCandidate &candidate,
                                      const YACReader::RandomComicPreferences &preferences,
                                      QRandomGenerator &generator)
{
    if (candidate.rows.isEmpty())
        return std::nullopt;

    if (preferences.mode == YACReader::RandomComicMode::Uniform)
        return randomComicRow(candidate.rows, candidate.exclude, generator);

    const auto history = YACReader::loadRandomComicHistory(preferences.historyLimit);
    const qint64 now = QDateTime::currentSecsSinceEpoch();
    return pickRandomComic(candidate, preferences, history, now, generator);
}

std::optional<RowRef> pickRandomComic(const RandomCandidate &candidate,
                                      const YACReader::RandomComicPreferences &preferences,
                                      const YACReader::RandomComicHistory &history,
                                      qint64 now,
                                      QRandomGenerator &generator)
{
    if (candidate.rows.isEmpty())
        return std::nullopt;

    if (preferences.mode == YACReader::RandomComicMode::Uniform)
        return randomComicRow(candidate.rows, candidate.exclude, generator);

    const RandomStates states = readStatesFor(candidate.libraries);
    return randomComicRowWeighted(candidate, states, history, preferences, now, generator);
}

}

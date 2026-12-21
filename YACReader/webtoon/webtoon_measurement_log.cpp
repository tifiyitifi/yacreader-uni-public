#include "webtoon_measurement_log.h"

#include "webtoon_cache.h"
#include "webtoon_detector.h"

#include <QDataStream>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QList>

#include <algorithm>

namespace Webtoon {
namespace {

constexpr quint32 kMagic = 0x594d4c31; // "YML1"
constexpr quint32 kFormatVersion = 1;
constexpr quint8 kPageRecord = 1;
constexpr quint8 kSeamRecord = 2;
// A corrupt length must not make the reader allocate the file's size.
constexpr quint32 kMaxRecord = 64 * 1024 * 1024;
// The log is the measurement that must survive the cache's 64-book limit, but it
// cannot grow without a bound either: a book measured again under a new key
// leaves its old log behind, and a reader who opens thousands of books would
// keep every one of them.
constexpr int kMaxLogs = 200;
constexpr qint64 kMaxBytes = 2LL * 1024 * 1024 * 1024;

// One page of the content measurement, in the encoding the blob already uses:
// a one-page state is the cheapest way to reuse `encodeContent` without
// touching the other 1824 pages.
QByteArray encodePage(const State &state, int page)
{
    State one;
    one.sizes = QVector<QSize>(1);
    one.contentMeasured = QVector<bool> { state.contentMeasured.value(page, false) };
    one.bands = QVector<QVector<EmptyBand>> { state.bands.value(page) };
    one.quiet = QVector<QVector<quint8>> { state.quiet.value(page) };
    one.dominant = QVector<QVector<quint8>> { state.dominant.value(page) };
    one.dominantPair = QVector<QVector<quint8>> { state.dominantPair.value(page) };
    one.neutral = QVector<QVector<quint8>> { state.neutral.value(page) };
    one.balloons = QVector<QVector<TextRegion>> { state.balloons.value(page) };
    one.textLines = QVector<QVector<TextRegion>> { state.textLines.value(page) };
    one.structure = QVector<QVector<quint8>> { state.structure.value(page) };
    one.paper = QVector<QVector<quint8>> { state.paper.value(page) };
    one.fill = QVector<QVector<quint8>> { state.fill.value(page) };
    one.tone = QVector<quint32> { state.tone.value(page, 0) };
    one.toneShare = QVector<QVector<quint8>> { state.toneShare.value(page) };
    one.ink = QVector<QVector<quint8>> { state.ink.value(page) };
    one.inkBins = QVector<QVector<quint16>> { state.inkBins.value(page) };
    one.inkScale = QVector<qreal> { state.inkScale.value(page, 0.0) };
    one.borderRows = QVector<QVector<int>> { state.borderRows.value(page) };
    one.frameInk = QVector<QVector<quint8>> { state.frameInk.value(page) };
    return encodeContent(one);
}

bool applyPage(const QByteArray &payload, State *state, int page)
{
    State one;
    decodeContent(payload, &one);
    if (one.contentMeasured.size() != 1) {
        return false;
    }
    state->contentMeasured[page] = one.contentMeasured.at(0);
    state->bands[page] = one.bands.value(0);
    state->quiet[page] = one.quiet.value(0);
    state->dominant[page] = one.dominant.value(0);
    state->dominantPair[page] = one.dominantPair.value(0);
    state->neutral[page] = one.neutral.value(0);
    state->balloons[page] = one.balloons.value(0);
    state->textLines[page] = one.textLines.value(0);
    state->structure[page] = one.structure.value(0);
    state->paper[page] = one.paper.value(0);
    state->fill[page] = one.fill.value(0);
    state->tone[page] = one.tone.value(0, 0);
    state->toneShare[page] = one.toneShare.value(0);
    state->ink[page] = one.ink.value(0);
    state->inkBins[page] = one.inkBins.value(0);
    state->inkScale[page] = one.inkScale.value(0, 0.0);
    state->borderRows[page] = one.borderRows.value(0);
    state->frameInk[page] = one.frameInk.value(0);
    return true;
}

} // namespace

QString MeasurementLog::pathFor(const QString &comicPath)
{
    return QDir(Cache::directory()).filePath(Cache::keyFor(comicPath) + QStringLiteral(".measure"));
}

void MeasurementLog::remove(const QString &comicPath)
{
    QFile::remove(pathFor(comicPath));
}

void MeasurementLog::clear()
{
    QDir dir(Cache::directory());
    const QFileInfoList entries = dir.entryInfoList(QStringList { QStringLiteral("*.measure") }, QDir::Files);
    for (const QFileInfo &entry : entries) {
        QFile::remove(entry.absoluteFilePath());
    }
}

bool MeasurementLog::open(const QString &comicPath, int pageCount)
{
    path = pageCount > 0 ? pathFor(comicPath) : QString();
    pages = pageCount;
    return !path.isEmpty();
}

bool MeasurementLog::holdsMeasurement() const
{
    return isOpen() && headerIsCurrent();
}

bool MeasurementLog::headerIsCurrent() const
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        return false;
    }
    QDataStream stream(&file);
    stream.setVersion(QDataStream::Qt_6_0);
    quint32 magic = 0;
    quint32 format = 0;
    quint32 analysis = 0;
    quint32 slicing = 0;
    quint32 pageCount = 0;
    stream >> magic >> format >> analysis >> slicing >> pageCount;
    return stream.status() == QDataStream::Ok && magic == kMagic && format == kFormatVersion &&
            int(analysis) == kAnalysisVersion && int(slicing) == kSlicingVersion && int(pageCount) == pages;
}

bool MeasurementLog::writeHeader(QFile *file) const
{
    QDataStream stream(file);
    stream.setVersion(QDataStream::Qt_6_0);
    stream << kMagic << kFormatVersion << quint32(kAnalysisVersion) << quint32(kSlicingVersion)
           << quint32(pages);
    return stream.status() == QDataStream::Ok;
}

int MeasurementLog::load(State *state) const
{
    if (state == nullptr || pages <= 0 || !headerIsCurrent()) {
        return 0;
    }
    state->contentMeasured.resize(pages);
    state->bands.resize(pages);
    state->quiet.resize(pages);
    state->dominant.resize(pages);
    state->dominantPair.resize(pages);
    state->neutral.resize(pages);
    state->balloons.resize(pages);
    state->textLines.resize(pages);
    state->structure.resize(pages);
    state->paper.resize(pages);
    state->fill.resize(pages);
    state->tone.resize(pages);
    state->toneShare.resize(pages);
    state->ink.resize(pages);
    state->inkBins.resize(pages);
    state->inkScale.resize(pages);
    state->borderRows.resize(pages);
    state->frameInk.resize(pages);
    while (state->joins.size() < pages - 1) {
        state->joins.append(-1);
    }

    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        return 0;
    }
    QDataStream stream(&file);
    stream.setVersion(QDataStream::Qt_6_0);
    quint32 magic = 0;
    quint32 format = 0;
    quint32 analysis = 0;
    quint32 slicing = 0;
    quint32 pageCount = 0;
    stream >> magic >> format >> analysis >> slicing >> pageCount;

    int applied = 0;
    while (!stream.atEnd()) {
        quint8 kind = 0;
        quint32 index = 0;
        quint32 size = 0;
        stream >> kind >> index >> size;
        if (stream.status() != QDataStream::Ok || size > kMaxRecord) {
            // A record cut short by a crash: everything before it is whole.
            break;
        }
        QByteArray payload(int(size), Qt::Uninitialized);
        if (size > 0 && stream.readRawData(payload.data(), int(size)) != int(size)) {
            break;
        }
        if (kind == kPageRecord && int(index) < pages) {
            if (applyPage(payload, state, int(index))) {
                ++applied;
            }
        } else if (kind == kSeamRecord && int(index) < pages - 1 && size == 1) {
            state->joins[int(index)] = qint8(payload.at(0));
            ++applied;
        }
    }
    return applied;
}

bool MeasurementLog::append(const State &state, const QSet<int> &pageSet, const QSet<int> &pairSet)
{
    if (!isOpen() || (pageSet.isEmpty() && pairSet.isEmpty())) {
        return false;
    }
    QDir().mkpath(Cache::directory());
    if (!headerIsCurrent()) {
        // Another analysis, another book, or no file yet: the log starts over.
        QFile fresh(path);
        if (!fresh.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
            return false;
        }
        if (!writeHeader(&fresh)) {
            return false;
        }
        fresh.close();
        trim();
    }

    QFile file(path);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Append)) {
        return false;
    }
    QDataStream stream(&file);
    stream.setVersion(QDataStream::Qt_6_0);

    QList<int> pagesToWrite = pageSet.values();
    std::sort(pagesToWrite.begin(), pagesToWrite.end());
    for (const int page : std::as_const(pagesToWrite)) {
        if (page < 0 || page >= pages) {
            continue;
        }
        const QByteArray payload = encodePage(state, page);
        stream << kPageRecord << quint32(page) << quint32(payload.size());
        stream.writeRawData(payload.constData(), payload.size());
    }
    QList<int> pairsToWrite = pairSet.values();
    std::sort(pairsToWrite.begin(), pairsToWrite.end());
    for (const int pair : std::as_const(pairsToWrite)) {
        if (pair < 0 || pair >= pages - 1 || pair >= state.joins.size()) {
            continue;
        }
        stream << kSeamRecord << quint32(pair) << quint32(1);
        const char value = char(state.joins.at(pair));
        stream.writeRawData(&value, 1);
    }
    file.flush();
    const bool ok = stream.status() == QDataStream::Ok && file.error() == QFileDevice::NoError;
    file.close();
    if (ok) {
        // The log may be the only record of a book measured under an older key, so
        // the folder is bounded again after every successful append, not only when
        // a header starts it over: otherwise a reader who opens many books keeps
        // the log of every one of them.
        trim();
    }
    return ok;
}

void MeasurementLog::trim() const
{
    QDir dir(Cache::directory());
    QFileInfoList entries = dir.entryInfoList(QStringList { QStringLiteral("*.measure") }, QDir::Files, QDir::Time);
    qint64 total = 0;
    for (int index = 0; index < entries.size(); ++index) {
        total += entries.at(index).size();
        if (index < kMaxLogs && total <= kMaxBytes) {
            continue;
        }
        QFile::remove(entries.at(index).absoluteFilePath());
    }
}

} // namespace Webtoon

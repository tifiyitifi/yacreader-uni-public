#include "webtoon_cache.h"

#include "webtoon_detector.h"
#include "webtoon_measurement_log.h"

#include <QCryptographicHash>
#include <QDataStream>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QStandardPaths>

namespace Webtoon {
namespace {

constexpr quint32 kMagic = 0x59414357; // "YACW"
constexpr int kFormatVersion = 17;
constexpr int kMaxCachedBooks = 64;

QString identityOf(const QString &comicPath)
{
    const QFileInfo info(comicPath);
    QString identity = info.absoluteFilePath() + "|" + QString::number(info.size()) + "|" +
            QString::number(info.lastModified().toMSecsSinceEpoch());
    // A folder comic has no size of its own; the number of files catches the
    // common case of pages being added or removed.
    if (info.isDir()) {
        identity += "|" + QString::number(QDir(comicPath).entryList(QDir::Files).size());
    }
    return identity;
}

QString filePathFor(const QString &comicPath)
{
    return QDir(Cache::directory()).filePath(Cache::keyFor(comicPath) + ".bin");
}

// A cap on the number of books plus the modification time of each file is
// enough at this size.
void trim()
{
    QDir dir(Cache::directory());
    QFileInfoList entries = dir.entryInfoList(QStringList { "*.bin" }, QDir::Files, QDir::Time);
    for (int index = kMaxCachedBooks; index < entries.size(); ++index) {
        const QFileInfo info = entries.at(index);
        QFile::remove(info.absoluteFilePath());
        // The cut table of an evicted book would never be read again.
        QFile::remove(info.dir().filePath(info.completeBaseName() + QStringLiteral(".cuts.txt")));
    }
}

} // namespace

QString Cache::directory()
{
    return QDir(QStandardPaths::writableLocation(QStandardPaths::CacheLocation)).filePath("webtoon");
}

QString Cache::keyFor(const QString &comicPath)
{
    QCryptographicHash hash(QCryptographicHash::Sha1);
    hash.addData(identityOf(comicPath).toUtf8());
    hash.addData(QByteArray::number(kSlicingVersion));
    // The measurement is versioned as well, not only the rule that turns it into
    // pages: a build whose analysis changed must not read the pages of another
    // one, and two builds must not keep overwriting each other's cache either.
    hash.addData(QByteArray::number(kAnalysisVersion));
    return QString::fromLatin1(hash.result().toHex());
}

QString Cache::cutsPathFor(const QString &comicPath)
{
    return QDir(directory()).filePath(keyFor(comicPath) + QStringLiteral(".cuts.txt"));
}

bool Cache::load(const QString &comicPath, State *state)
{
    QFile file(filePathFor(comicPath));
    if (!file.open(QIODevice::ReadOnly)) {
        return false;
    }

    QDataStream stream(&file);
    stream.setVersion(QDataStream::Qt_6_0);

    quint32 magic = 0;
    int formatVersion = 0;
    int slicingVersion = 0;
    qreal storedAspect = 0;
    bool decided = false;
    bool webtoon = false;
    bool complete = false;
    int pageCount = 0;
    int joinCount = 0;
    stream >> magic >> formatVersion >> slicingVersion >> storedAspect >> decided >> webtoon >> complete >> pageCount >> joinCount;
    if (stream.status() != QDataStream::Ok || magic != kMagic || formatVersion != kFormatVersion ||
        slicingVersion != kSlicingVersion || pageCount < 0 || joinCount < 0 || joinCount > pageCount) {
        return false;
    }

    State loaded;
    loaded.decided = decided;
    loaded.webtoon = webtoon;
    loaded.complete = complete;
    loaded.aspect = storedAspect;
    loaded.sizes.reserve(pageCount);
    for (int index = 0; index < pageCount; ++index) {
        int width = 0;
        int height = 0;
        stream >> width >> height;
        if (stream.status() != QDataStream::Ok) {
            return false;
        }
        loaded.sizes.append((width > 0 && height > 0) ? QSize(width, height) : QSize());
    }
    loaded.joins.reserve(joinCount);
    for (int index = 0; index < joinCount; ++index) {
        qint8 join = -1;
        stream >> join;
        if (stream.status() != QDataStream::Ok) {
            return false;
        }
        loaded.joins.append(join);
    }
    QByteArray content;
    stream >> content;
    if (stream.status() != QDataStream::Ok) {
        return false;
    }
    decodeContent(content, &loaded);
    QByteArray rotations;
    stream >> rotations;
    if (stream.status() != QDataStream::Ok) {
        return false;
    }
    loaded.rotations = decodeTransforms(rotations);
    QByteArray forcedSplits;
    stream >> forcedSplits;
    if (stream.status() != QDataStream::Ok) {
        return false;
    }
    loaded.forcedSplits = decodeForcedSplits(forcedSplits);
    QByteArray background;
    stream >> background;
    if (stream.status() != QDataStream::Ok) {
        return false;
    }
    decodeBackground(background, &loaded);
    stream >> loaded.analysisVersion;
    if (stream.status() != QDataStream::Ok) {
        return false;
    }
    QByteArray userMarks;
    stream >> userMarks;
    if (stream.status() != QDataStream::Ok) {
        return false;
    }
    loaded.userMarks = decodeUserMarks(userMarks).marks;

    if (state != nullptr) {
        *state = loaded;
    }
    return true;
}

void Cache::save(const QString &comicPath, const State &state, bool withContent)
{
    QDir().mkpath(directory());

    QFile file(filePathFor(comicPath));
    if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        return;
    }

    QDataStream stream(&file);
    stream.setVersion(QDataStream::Qt_6_0);
    stream << kMagic << kFormatVersion << kSlicingVersion << state.aspect << state.decided << state.webtoon
           << state.complete << int(state.sizes.size()) << int(state.joins.size());
    for (const QSize &size : state.sizes) {
        stream << size.width() << size.height();
    }
    for (const qint8 join : state.joins) {
        stream << join;
    }
    stream << (withContent ? encodeContent(state) : QByteArray()) << encodeTransforms(state.rotations)
           << encodeForcedSplits(state.forcedSplits) << encodeBackground(state) << state.analysisVersion
           << encodeUserMarks(state.userMarks);

    trim();
}

void Cache::remove(const QString &comicPath)
{
    QFile::remove(filePathFor(comicPath));
    QFile::remove(cutsPathFor(comicPath));
    MeasurementLog::remove(comicPath);
}

void Cache::clear()
{
    QDir dir(directory());
    const QFileInfoList entries = dir.entryInfoList(QStringList { "*.bin", "*.cuts.txt" }, QDir::Files);
    for (const QFileInfo &entry : entries) {
        QFile::remove(entry.absoluteFilePath());
    }
    MeasurementLog::clear();
}

} // namespace Webtoon

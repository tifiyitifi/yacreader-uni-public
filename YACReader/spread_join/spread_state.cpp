#include "spread_state.h"

#include <QCryptographicHash>
#include <QDataStream>
#include <QDir>
#include <QFileInfo>

namespace SpreadJoin {
namespace {

constexpr quint32 kMagic = 0x59535354; // "YSST"

} // namespace

bool ScanState::isValidFor(int pageCount, int sensitivity, int maxOverlap) const
{
    return !isEmpty() && detectorVersion == kSpreadAnalysisVersion && this->sensitivity == sensitivity &&
            this->maxOverlap == maxOverlap && this->pageCount == pageCount && shapes.size() == pageCount &&
            pairs.size() == qMax(0, pageCount - 1) && analyses.size() == pairs.size() && scannedThrough >= -1 &&
            scannedThrough < pageCount;
}

QByteArray encodeScanState(const ScanState &state)
{
    QByteArray data;
    QDataStream stream(&data, QIODevice::WriteOnly);
    stream.setVersion(QDataStream::Qt_6_0);

    stream << kMagic << qint32(kSpreadScanFormatVersion) << qint32(state.pageCount) << qint32(state.scannedThrough)
           << bool(state.aborted) << qint32(state.sensitivity) << qint32(state.maxOverlap)
           << qint32(state.detectorVersion) << qint32(state.shapes.size());
    for (const PageShape &shape : state.shapes) {
        stream << qint32(shape.width) << qint32(shape.height) << bool(shape.known);
    }

    stream << qint32(state.pairs.size());
    for (int index = 0; index < state.pairs.size(); ++index) {
        const PairState pair = state.pairs.at(index);
        stream << quint8(pair);
        if (pair == PairState::Spread) {
            const SpreadAnalysis analysis = index < state.analyses.size() ? state.analyses.at(index)
                                                                          : SpreadAnalysis();
            // Only the geometry the renderer draws with is needed. The score
            // and the diagnostics stay in memory; they are not a verdict.
            stream << quint8(analysis.seamSide) << qint32(analysis.trimA) << qint32(analysis.trimB)
                   << qint32(analysis.overlap);
        }
    }
    return data;
}

bool decodeScanState(const QByteArray &data, ScanState *state)
{
    if (state == nullptr || data.isEmpty()) {
        return false;
    }

    QDataStream stream(data);
    stream.setVersion(QDataStream::Qt_6_0);

    quint32 magic = 0;
    qint32 formatVersion = 0;
    qint32 pageCount = 0;
    qint32 scannedThrough = -1;
    bool aborted = false;
    qint32 sensitivity = 0;
    qint32 maxOverlap = 0;
    qint32 detectorVersion = 0;
    qint32 shapeCount = 0;
    stream >> magic >> formatVersion >> pageCount >> scannedThrough >> aborted >> sensitivity >> maxOverlap >>
            detectorVersion >> shapeCount;
    if (stream.status() != QDataStream::Ok || magic != kMagic || formatVersion != kSpreadScanFormatVersion) {
        return false;
    }
    if (pageCount <= 0 || pageCount > 200000 || shapeCount != pageCount || scannedThrough < -1 ||
        scannedThrough >= pageCount || sensitivity < 0 || sensitivity > 3 || maxOverlap < 0 || maxOverlap > 50 ||
        detectorVersion < 0) {
        return false;
    }

    ScanState loaded;
    loaded.pageCount = pageCount;
    loaded.scannedThrough = scannedThrough;
    loaded.aborted = aborted;
    loaded.sensitivity = sensitivity;
    loaded.maxOverlap = maxOverlap;
    loaded.detectorVersion = detectorVersion;

    loaded.shapes.reserve(shapeCount);
    for (int index = 0; index < shapeCount; ++index) {
        qint32 width = 0;
        qint32 height = 0;
        bool known = false;
        stream >> width >> height >> known;
        if (stream.status() != QDataStream::Ok || width < 0 || height < 0 || width > 1000000 ||
            height > 1000000) {
            return false;
        }
        PageShape shape;
        shape.width = width;
        shape.height = height;
        shape.known = known;
        loaded.shapes.append(shape);
    }

    qint32 pairCount = 0;
    stream >> pairCount;
    if (stream.status() != QDataStream::Ok || pairCount != qMax(0, pageCount - 1)) {
        return false;
    }

    loaded.pairs.reserve(pairCount);
    loaded.analyses = QVector<SpreadAnalysis>(pairCount);
    for (int index = 0; index < pairCount; ++index) {
        quint8 pairValue = 0;
        stream >> pairValue;
        if (stream.status() != QDataStream::Ok || pairValue > 2) {
            return false;
        }
        const PairState pair = static_cast<PairState>(pairValue);
        loaded.pairs.append(pair);
        if (pair != PairState::Spread) {
            continue;
        }
        quint8 seamSide = 0;
        qint32 trimA = 0;
        qint32 trimB = 0;
        qint32 overlap = 0;
        stream >> seamSide >> trimA >> trimB >> overlap;
        if (stream.status() != QDataStream::Ok || seamSide > 2 || trimA < 0 || trimB < 0 || overlap < 0 ||
            trimA > 1000000 || trimB > 1000000 || overlap > 1000000) {
            return false;
        }
        SpreadAnalysis analysis;
        analysis.continuous = true;
        analysis.seamSide = static_cast<SeamSide>(seamSide);
        analysis.trimA = trimA;
        analysis.trimB = trimB;
        analysis.overlap = overlap;
        analysis.aHasContent = true;
        analysis.bHasContent = true;
        analysis.score = 1.0f;
        loaded.analyses[index] = analysis;
    }

    *state = loaded;
    return true;
}

QString comicIdentity(const QString &comicPath)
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

QString storageKey(const QString &comicPath, int formatVersion)
{
    QCryptographicHash hash(QCryptographicHash::Sha1);
    hash.addData(comicIdentity(comicPath).toUtf8());
    hash.addData(QByteArray::number(formatVersion));
    return QString::fromLatin1(hash.result().toHex());
}

} // namespace SpreadJoin

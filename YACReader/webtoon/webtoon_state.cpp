#include "webtoon_state.h"

#include <QDataStream>
#include <QIODevice>

namespace Webtoon {
namespace {

constexpr quint32 kMaxPages = 200000;
constexpr quint32 kMaxMarks = 200000;
constexpr quint32 kMaxBands = 100000;
constexpr quint32 kContentMagic = 0x57424332; // "WBC2"
// The hand-made marks follow the measurement in the same blob: a reader that only
// knows the measurement stops after the last page, and a reader that knows the
// marks reads them only when the blob carries them. That keeps the content format
// version, and so every stored measurement, as it was.
constexpr quint32 kManualMagic = 0x574d4a32; // "WMJ2"
// The pages a jump cut starts a run at, appended after the manual marks.
constexpr quint32 kAnchorMagic = 0x57414e32; // "WAN2"
constexpr quint32 kBackgroundMagic = 0x57424732; // "WBG2"
constexpr quint32 kBackgroundVersion = 2;
// A hand-made cut is a row of a file page, and a change of the cutting rules
// makes that row mean another drawing. The blob therefore carries the rule
// version it was made under (see `kSlicingVersion`).
constexpr quint32 kSplitsMagic = 0x57465332; // "WFS2"
// The orientation marks carry their own magic inside the same database column
// as the old quarter-turn list, so the column does not change.
constexpr quint32 kTransformMagic = 0x57545232; // "WTR2"
constexpr quint32 kTransformVersion = 1;
// A coarse profile cannot be longer than one byte per 8 stored rows of a page;
// the cap is a guard against a corrupt blob, not a real limit.
constexpr quint32 kMaxProfileBytes = 1000000;

} // namespace

bool cutTableFitsPages(const QVector<BandedSlice> &table, const QVector<QSize> &pageSizes)
{
    if (table.isEmpty() || pageSizes.isEmpty()) {
        return false;
    }
    int lastPage = -1;
    int lastBottom = 0;
    for (const BandedSlice &page : table) {
        if (page.bands.isEmpty()) {
            return false;
        }
        for (const Slice &band : page.bands) {
            if (band.sourcePage < 0 || band.sourcePage >= pageSizes.size()) {
                return false;
            }
            // A file page whose size was never measured cannot prove the band is
            // inside it, so a table that names it is not usable either.
            const QSize size = pageSizes.at(band.sourcePage);
            if (!size.isValid() || size.width() <= 0 || size.height() <= 0) {
                return false;
            }
            if (band.top < 0 || band.bottom <= band.top || band.bottom > size.height()) {
                return false;
            }
            // Reading order: a virtual page never goes back to a file page the
            // book has already left, and two bands of one file page never claim
            // the same rows. An overlap from a bad layer answer would make the
            // next join impossible, so the table is refused before it is shown.
            if (band.sourcePage < lastPage) {
                return false;
            }
            if (band.sourcePage == lastPage && band.top < lastBottom) {
                return false;
            }
            lastPage = band.sourcePage;
            lastBottom = band.bottom;
        }
    }
    return true;
}

QByteArray encodeContent(const State &state)
{
    QByteArray data;
    QDataStream stream(&data, QIODevice::WriteOnly);
    stream.setVersion(QDataStream::Qt_6_0);

    stream << kContentMagic << kContentVersion;
    const int pageCount = state.sizes.size();
    stream << quint32(pageCount);
    for (int page = 0; page < pageCount; ++page) {
        const bool measured = state.contentMeasured.value(page, false);
        stream << quint8(measured ? 1 : 0);

        const QVector<EmptyBand> bands = state.bands.value(page);
        stream << quint32(bands.size());
        for (const EmptyBand &band : bands) {
            stream << qint32(band.top) << qint32(band.bottom)
                   << band.red << band.green << band.blue << quint8(qBound(0, band.drift, 255));
            stream << band.neutral;
            stream << band.uniform;
            stream << quint32(band.profile.size());
            for (const quint8 value : band.profile) {
                stream << value;
            }
            // 22 added the signature of the bands touching the blank, `kStructureBins`
            // bytes each; a blank at the page edge keeps an empty one.
            stream << quint32(band.aboveStructure.size());
            for (const quint8 value : band.aboveStructure) {
                stream << value;
            }
            stream << quint32(band.belowStructure.size());
            for (const quint8 value : band.belowStructure) {
                stream << value;
            }
        }

        const QVector<quint8> quiet = state.quiet.value(page);
        stream << quint32(quiet.size());
        for (const quint8 value : quiet) {
            stream << value;
        }

        const QVector<quint8> dominant = state.dominant.value(page);
        stream << quint32(dominant.size());
        for (const quint8 value : dominant) {
            stream << value;
        }

        const QVector<quint8> dominantPair = state.dominantPair.value(page);
        stream << quint32(dominantPair.size());
        for (const quint8 value : dominantPair) {
            stream << value;
        }

        const QVector<quint8> neutral = state.neutral.value(page);
        stream << quint32(neutral.size());
        for (const quint8 value : neutral) {
            stream << value;
        }

        const QVector<TextRegion> balloons = state.balloons.value(page);
        stream << quint32(balloons.size());
        for (const TextRegion &region : balloons) {
            stream << qint32(region.top) << qint32(region.bottom);
            stream << qint32(region.frameTop) << qint32(region.frameBottom);
            stream << qint32(region.frameLeft) << qint32(region.frameRight);
            stream << quint32(region.fill);
            // 22 added the tail: the tag of its direction and the stored tip.
            stream << qint32(region.tailX) << qint32(region.tailY) << quint8(region.tailDirection);
        }

        // The lines the balloons were merged from. 20 added them, with the fill
        // colour of each balloon; a blob of an older content version is not read,
        // so the book is measured again.
        const QVector<TextRegion> textLines = state.textLines.value(page);
        stream << quint32(textLines.size());
        for (const TextRegion &line : textLines) {
            stream << qint32(line.top) << qint32(line.bottom) << quint32(line.fill);
        }

        const QVector<quint8> structure = state.structure.value(page);
        stream << quint32(structure.size());
        for (const quint8 value : structure) {
            stream << value;
        }

        const QVector<quint8> paper = state.paper.value(page);
        stream << quint32(paper.size());
        for (const quint8 value : paper) {
            stream << value;
        }

        const QVector<quint8> fill = state.fill.value(page);
        stream << quint32(fill.size());
        for (const quint8 value : fill) {
            stream << value;
        }

        // The page's own tone and its share profile. 19 added them; a blob of an
        // older content version is not read, so the book is measured again.
        stream << state.tone.value(page, 0);
        const QVector<quint8> toneShare = state.toneShare.value(page);
        stream << quint32(toneShare.size());
        for (const quint8 value : toneShare) {
            stream << value;
        }

        // The ink of each analysis row, and how many stored rows one analysis
        // row covers. `kContentVersion` 17 introduced them as a share of the
        // row's columns; 18 counts strong pixel steps instead. A blob of either
        // older version is read as an unmeasured book (the reader measures it
        // again at the current analysis version).
        const QVector<quint8> ink = state.ink.value(page);
        stream << quint32(ink.size());
        for (const quint8 value : ink) {
            stream << value;
        }
        stream << double(state.inkScale.value(page, 0.0));

        // Where the ink of each analysis row is, as one 16-bit mask per row. 21
        // added it, with the columns of a balloon's frame: a row can now be asked
        // whether its ink is the balloon's outline or a stroke across its white.
        const QVector<quint16> inkBins = state.inkBins.value(page);
        stream << quint32(inkBins.size());
        for (const quint16 mask : inkBins) {
            stream << mask;
        }

        // 22 added the rows of a panel border, and how much ink each analysis row
        // carries inside a balloon's fill.
        const QVector<int> borderRows = state.borderRows.value(page);
        stream << quint32(borderRows.size());
        for (const int row : borderRows) {
            stream << qint32(row);
        }
        const QVector<quint8> frameInk = state.frameInk.value(page);
        stream << quint32(frameInk.size());
        for (const quint8 value : frameInk) {
            stream << value;
        }
    }

    stream << kManualMagic;
    stream << quint32(state.manualJoins.size());
    for (const QPoint &mark : state.manualJoins) {
        stream << qint32(mark.x()) << qint32(mark.y());
    }
    stream << quint32(state.seamOverrides.size());
    for (const qint8 value : state.seamOverrides) {
        stream << value;
    }
    // The jump anchors are their own trailer, so a blob written before they
    // existed still reads as a complete measurement.
    stream << kAnchorMagic;
    stream << quint32(state.cutAnchors.size());
    for (const int page : state.cutAnchors) {
        stream << qint32(page);
    }
    return data;
}

void decodeContent(const QByteArray &data, State *state)
{
    if (state == nullptr || data.isEmpty()) {
        return;
    }

    // The byte profiles are the bulk of a stored measurement. Reading them one
    // value at a time through `operator>>` cost tens of seconds on a 20+ MB blob
    // in a debug build, on the GUI thread, under the loading message; `resize` +
    // one raw read is a memcpy of the same bytes (`operator<<(quint8)` writes one
    // byte each).
    const auto readProfile = [](QDataStream &stream, quint32 count, quint32 limit,
                                QVector<quint8> *out) {
        if (stream.status() != QDataStream::Ok || count > limit) {
            return false;
        }
        out->resize(int(count));
        if (count == 0) {
            return true;
        }
        return stream.readRawData(reinterpret_cast<char *>(out->data()), int(count)) == int(count);
    };

    QDataStream stream(data);
    stream.setVersion(QDataStream::Qt_6_0);

    quint32 magic = 0;
    quint32 version = 0;
    stream >> magic >> version;
    if (stream.status() != QDataStream::Ok || magic != kContentMagic || version != kContentVersion) {
        return;
    }

    quint32 pageCount = 0;
    stream >> pageCount;
    if (stream.status() != QDataStream::Ok || pageCount > kMaxPages) {
        return;
    }

    QVector<QVector<EmptyBand>> bands;
    QVector<QVector<quint8>> quiet;
    QVector<QVector<quint8>> dominant;
    QVector<QVector<quint8>> dominantPair;
    QVector<QVector<quint8>> neutral;
    QVector<QVector<TextRegion>> balloons;
    QVector<QVector<TextRegion>> textLines;
    QVector<QVector<quint8>> structure;
    QVector<QVector<quint8>> paper;
    QVector<QVector<quint8>> fill;
    QVector<quint32> tone;
    QVector<QVector<quint8>> toneShare;
    QVector<QVector<quint8>> ink;
    QVector<QVector<quint16>> inkBins;
    QVector<QVector<quint8>> frameInk;
    QVector<QVector<int>> borderRows;
    QVector<qreal> inkScale;
    QVector<bool> measured;
    bands.reserve(int(pageCount));
    quiet.reserve(int(pageCount));
    dominant.reserve(int(pageCount));
    dominantPair.reserve(int(pageCount));
    neutral.reserve(int(pageCount));
    balloons.reserve(int(pageCount));
    textLines.reserve(int(pageCount));
    structure.reserve(int(pageCount));
    paper.reserve(int(pageCount));
    fill.reserve(int(pageCount));
    tone.reserve(int(pageCount));
    toneShare.reserve(int(pageCount));
    ink.reserve(int(pageCount));
    inkBins.reserve(int(pageCount));
    frameInk.reserve(int(pageCount));
    borderRows.reserve(int(pageCount));
    inkScale.reserve(int(pageCount));
    measured.reserve(int(pageCount));

    for (quint32 page = 0; page < pageCount; ++page) {
        quint8 pageMeasured = 0;
        stream >> pageMeasured;

        quint32 bandCount = 0;
        stream >> bandCount;
        if (stream.status() != QDataStream::Ok || bandCount > kMaxBands) {
            return;
        }
        QVector<EmptyBand> pageBands;
        pageBands.reserve(int(bandCount));
        for (quint32 index = 0; index < bandCount; ++index) {
            qint32 top = 0;
            qint32 bottom = 0;
            quint8 red = 0;
            quint8 green = 0;
            quint8 blue = 0;
            quint8 drift = 0;
            stream >> top >> bottom >> red >> green >> blue >> drift;
            if (stream.status() != QDataStream::Ok) {
                return;
            }
            quint8 neutralShare = 0;
            stream >> neutralShare;
            if (stream.status() != QDataStream::Ok) {
                return;
            }
            quint8 uniformShare = 100;
            stream >> uniformShare;
            if (stream.status() != QDataStream::Ok) {
                return;
            }
            quint32 profileBytes = 0;
            stream >> profileBytes;
            if (stream.status() != QDataStream::Ok || profileBytes > kMaxProfileBytes) {
                return;
            }
            QVector<quint8> profile;
            if (!readProfile(stream, profileBytes, kMaxProfileBytes, &profile)) {
                return;
            }
            quint32 aboveBytes = 0;
            stream >> aboveBytes;
            if (stream.status() != QDataStream::Ok || aboveBytes > kStructureBins) {
                return;
            }
            QVector<quint8> aboveStructure;
            if (!readProfile(stream, aboveBytes, kStructureBins, &aboveStructure)) {
                return;
            }
            quint32 belowBytes = 0;
            stream >> belowBytes;
            if (stream.status() != QDataStream::Ok || belowBytes > kStructureBins) {
                return;
            }
            QVector<quint8> belowStructure;
            if (!readProfile(stream, belowBytes, kStructureBins, &belowStructure)) {
                return;
            }
            EmptyBand band;
            band.top = top;
            band.bottom = bottom;
            band.red = red;
            band.green = green;
            band.blue = blue;
            band.drift = drift;
            band.neutral = neutralShare;
            band.uniform = uniformShare;
            band.profile = profile;
            band.aboveStructure = aboveStructure;
            band.belowStructure = belowStructure;
            pageBands.append(band);
        }

        quint32 quietCount = 0;
        stream >> quietCount;
        if (stream.status() != QDataStream::Ok || quietCount > 1000000) {
            return;
        }
        QVector<quint8> pageQuiet;
        if (!readProfile(stream, quietCount, 1000000, &pageQuiet)) {
            return;
        }

        quint32 dominantCount = 0;
        stream >> dominantCount;
        if (stream.status() != QDataStream::Ok || dominantCount > 1000000) {
            return;
        }
        QVector<quint8> pageDominant;
        if (!readProfile(stream, dominantCount, 1000000, &pageDominant)) {
            return;
        }

        quint32 dominantPairCount = 0;
        stream >> dominantPairCount;
        if (stream.status() != QDataStream::Ok || dominantPairCount > 1000000) {
            return;
        }
        QVector<quint8> pageDominantPair;
        if (!readProfile(stream, dominantPairCount, 1000000, &pageDominantPair)) {
            return;
        }

        quint32 neutralCount = 0;
        stream >> neutralCount;
        if (stream.status() != QDataStream::Ok || neutralCount > 1000000) {
            return;
        }
        QVector<quint8> pageNeutral;
        if (!readProfile(stream, neutralCount, 1000000, &pageNeutral)) {
            return;
        }

        quint32 balloonCount = 0;
        stream >> balloonCount;
        if (stream.status() != QDataStream::Ok || balloonCount > kMaxBands) {
            return;
        }
        QVector<TextRegion> pageBalloons;
        pageBalloons.reserve(int(balloonCount));
        for (quint32 index = 0; index < balloonCount; ++index) {
            qint32 top = 0;
            qint32 bottom = 0;
            qint32 frameTop = 0;
            qint32 frameBottom = 0;
            qint32 frameLeft = 0;
            qint32 frameRight = 0;
            quint32 fill = 0;
            qint32 tailX = 0;
            qint32 tailY = 0;
            quint8 tailDirection = 0;
            stream >> top >> bottom >> frameTop >> frameBottom >> frameLeft >> frameRight >> fill >> tailX >> tailY >>
                    tailDirection;
            if (stream.status() != QDataStream::Ok || tailDirection > quint8(TailDirection::Right)) {
                return;
            }
            pageBalloons.append({ top, bottom, frameTop, frameBottom, fill, frameLeft, frameRight, tailX, tailY,
                                  TailDirection(tailDirection) });
        }

        quint32 lineCount = 0;
        stream >> lineCount;
        if (stream.status() != QDataStream::Ok || lineCount > kMaxBands) {
            return;
        }
        QVector<TextRegion> pageLines;
        pageLines.reserve(int(lineCount));
        for (quint32 index = 0; index < lineCount; ++index) {
            qint32 top = 0;
            qint32 bottom = 0;
            quint32 fill = 0;
            stream >> top >> bottom >> fill;
            if (stream.status() != QDataStream::Ok) {
                return;
            }
            pageLines.append({ top, bottom, 0, 0, fill });
        }

        quint32 structureCount = 0;
        stream >> structureCount;
        if (stream.status() != QDataStream::Ok || structureCount > kMaxProfileBytes) {
            return;
        }
        QVector<quint8> pageStructure;
        if (!readProfile(stream, structureCount, kMaxProfileBytes, &pageStructure)) {
            return;
        }

        quint32 paperCount = 0;
        stream >> paperCount;
        if (stream.status() != QDataStream::Ok || paperCount > kMaxProfileBytes) {
            return;
        }
        QVector<quint8> pagePaper;
        if (!readProfile(stream, paperCount, kMaxProfileBytes, &pagePaper)) {
            return;
        }

        quint32 fillCount = 0;
        stream >> fillCount;
        if (stream.status() != QDataStream::Ok || fillCount > kMaxProfileBytes) {
            return;
        }
        QVector<quint8> pageFill;
        if (!readProfile(stream, fillCount, kMaxProfileBytes, &pageFill)) {
            return;
        }

        quint32 pageTone = 0;
        stream >> pageTone;
        if (stream.status() != QDataStream::Ok) {
            return;
        }
        quint32 toneShareCount = 0;
        stream >> toneShareCount;
        if (stream.status() != QDataStream::Ok || toneShareCount > kMaxProfileBytes) {
            return;
        }
        QVector<quint8> pageToneShare;
        if (!readProfile(stream, toneShareCount, kMaxProfileBytes, &pageToneShare)) {
            return;
        }

        bands.append(pageBands);
        quiet.append(pageQuiet);
        dominant.append(pageDominant);
        dominantPair.append(pageDominantPair);
        neutral.append(pageNeutral);
        balloons.append(pageBalloons);
        textLines.append(pageLines);
        structure.append(pageStructure);
        paper.append(pagePaper);
        fill.append(pageFill);
        tone.append(pageTone);
        toneShare.append(pageToneShare);
        measured.append(pageMeasured != 0);

        quint32 inkCount = 0;
        stream >> inkCount;
        if (stream.status() != QDataStream::Ok || inkCount > kMaxProfileBytes) {
            return;
        }
        QVector<quint8> pageInk;
        if (!readProfile(stream, inkCount, kMaxProfileBytes, &pageInk)) {
            return;
        }
        double pageInkScale = 0.0;
        stream >> pageInkScale;
        if (stream.status() != QDataStream::Ok) {
            return;
        }
        quint32 inkBinCount = 0;
        stream >> inkBinCount;
        if (stream.status() != QDataStream::Ok || inkBinCount > kMaxProfileBytes) {
            return;
        }
        QVector<quint16> pageInkBins;
        if (stream.status() != QDataStream::Ok || inkBinCount > kMaxProfileBytes) {
            return;
        }
        // One raw read and a byte swap: the masks are the largest 16-bit array in
        // a measurement, and streaming them one by one is the slowest part of an
        // open (they are written big-endian by `operator<<(quint16)`).
        pageInkBins.resize(int(inkBinCount));
        if (inkBinCount > 0) {
            QByteArray raw;
            raw.resize(int(inkBinCount) * 2);
            if (stream.readRawData(raw.data(), raw.size()) != raw.size()) {
                return;
            }
            const uchar *bytes = reinterpret_cast<const uchar *>(raw.constData());
            for (int index = 0; index < pageInkBins.size(); ++index) {
                pageInkBins[index] = quint16((bytes[2 * index] << 8) | bytes[2 * index + 1]);
            }
        }
        ink.append(pageInk);
        inkScale.append(qreal(pageInkScale));
        inkBins.append(pageInkBins);

        quint32 borderCount = 0;
        stream >> borderCount;
        if (stream.status() != QDataStream::Ok || borderCount > kMaxProfileBytes) {
            return;
        }
        QVector<int> pageBorderRows;
        pageBorderRows.reserve(int(borderCount));
        for (quint32 index = 0; index < borderCount; ++index) {
            qint32 row = 0;
            stream >> row;
            if (stream.status() != QDataStream::Ok) {
                return;
            }
            pageBorderRows.append(row);
        }
        quint32 frameInkCount = 0;
        stream >> frameInkCount;
        if (stream.status() != QDataStream::Ok || frameInkCount > kMaxProfileBytes) {
            return;
        }
        QVector<quint8> pageFrameInk;
        if (!readProfile(stream, frameInkCount, kMaxProfileBytes, &pageFrameInk)) {
            return;
        }
        borderRows.append(pageBorderRows);
        frameInk.append(pageFrameInk);
    }

    // The hand-made joins are a trailer: a blob written before they existed ends
    // here, and the measurement is still complete.
    QVector<QPoint> manualJoins;
    QVector<qint8> seamOverrides;
    QVector<int> cutAnchors;
    if (stream.status() == QDataStream::Ok && !stream.atEnd()) {
        quint32 manualMagic = 0;
        stream >> manualMagic;
        if (manualMagic == kManualMagic) {
            quint32 joinCount = 0;
            stream >> joinCount;
            if (stream.status() == QDataStream::Ok && joinCount <= kMaxMarks) {
                manualJoins.reserve(int(joinCount));
                for (quint32 index = 0; index < joinCount; ++index) {
                    qint32 page = 0;
                    qint32 row = 0;
                    stream >> page >> row;
                    if (stream.status() != QDataStream::Ok) {
                        return;
                    }
                    manualJoins.append(QPoint(page, row));
                }
                quint32 seamCount = 0;
                stream >> seamCount;
                if (stream.status() == QDataStream::Ok && seamCount <= kMaxMarks) {
                    seamOverrides.reserve(int(seamCount));
                    for (quint32 index = 0; index < seamCount; ++index) {
                        qint8 value = -1;
                        stream >> value;
                        if (stream.status() != QDataStream::Ok) {
                            return;
                        }
                        seamOverrides.append(value);
                    }
                    // The jump anchors follow the seams: a blob written before them
                    // ends here, and the measurement is still complete.
                    if (stream.status() == QDataStream::Ok && !stream.atEnd()) {
                        quint32 anchorMagic = 0;
                        stream >> anchorMagic;
                        if (anchorMagic == kAnchorMagic) {
                            quint32 anchorCount = 0;
                            stream >> anchorCount;
                            if (stream.status() == QDataStream::Ok && anchorCount <= kMaxPages) {
                                cutAnchors.reserve(int(anchorCount));
                                for (quint32 index = 0; index < anchorCount; ++index) {
                                    qint32 page = 0;
                                    stream >> page;
                                    if (stream.status() != QDataStream::Ok) {
                                        return;
                                    }
                                    cutAnchors.append(page);
                                }
                            }
                        }
                    }
                }
            }
        }
    }

    state->bands = bands;
    state->quiet = quiet;
    state->dominant = dominant;
    state->dominantPair = dominantPair;
    state->neutral = neutral;
    state->balloons = balloons;
    state->textLines = textLines;
    state->structure = structure;
    state->paper = paper;
    state->fill = fill;
    state->tone = tone;
    state->toneShare = toneShare;
    state->ink = ink;
    state->inkBins = inkBins;
    state->frameInk = frameInk;
    state->borderRows = borderRows;
    state->inkScale = inkScale;
    state->contentMeasured = measured;
    state->manualJoins = manualJoins;
    state->seamOverrides = seamOverrides;
    state->cutAnchors = cutAnchors;
}

QByteArray encodeBackground(const State &state)
{
    QByteArray data;
    QDataStream stream(&data, QIODevice::WriteOnly);
    stream.setVersion(QDataStream::Qt_6_0);

    stream << kBackgroundMagic << kBackgroundVersion;

    stream << quint32(state.background.size());
    for (const BackgroundColor &color : state.background) {
        stream << qint32(color.red) << qint32(color.green) << qint32(color.blue)
               << qint32(color.tolerance);
    }

    stream << quint32(state.backgroundCandidates.size());
    for (const BackgroundCandidate &candidate : state.backgroundCandidates) {
        stream << qint32(candidate.color.red) << qint32(candidate.color.green) << qint32(candidate.color.blue)
               << qint32(candidate.color.tolerance) << qint32(candidate.pages) << qint32(candidate.bands);
        stream << quint32(candidate.examples.size());
        for (const int example : candidate.examples) {
            stream << qint32(example);
        }
    }
    stream << quint8(state.backgroundAsked ? 1 : 0);
    return data;
}

void decodeBackground(const QByteArray &data, State *state)
{
    if (state == nullptr || data.isEmpty()) {
        return;
    }

    QDataStream stream(data);
    stream.setVersion(QDataStream::Qt_6_0);

    quint32 magic = 0;
    quint32 version = 0;
    stream >> magic >> version;
    if (stream.status() != QDataStream::Ok || magic != kBackgroundMagic || version != kBackgroundVersion) {
        return;
    }

    quint32 choiceCount = 0;
    stream >> choiceCount;
    if (stream.status() != QDataStream::Ok || choiceCount > 256) {
        return;
    }
    QVector<BackgroundColor> background;
    background.reserve(int(choiceCount));
    for (quint32 index = 0; index < choiceCount; ++index) {
        qint32 red = 0;
        qint32 green = 0;
        qint32 blue = 0;
        qint32 tolerance = 12;
        stream >> red >> green >> blue >> tolerance;
        if (stream.status() != QDataStream::Ok) {
            return;
        }
        BackgroundColor color;
        color.red = red;
        color.green = green;
        color.blue = blue;
        color.tolerance = tolerance;
        background.append(color);
    }

    quint32 candidateCount = 0;
    stream >> candidateCount;
    if (stream.status() != QDataStream::Ok || candidateCount > 256) {
        return;
    }
    QVector<BackgroundCandidate> candidates;
    candidates.reserve(int(candidateCount));
    for (quint32 index = 0; index < candidateCount; ++index) {
        BackgroundCandidate candidate;
        qint32 red = 0;
        qint32 green = 0;
        qint32 blue = 0;
        qint32 tolerance = 12;
        qint32 pages = 0;
        qint32 bands = 0;
        stream >> red >> green >> blue >> tolerance >> pages >> bands;
        if (stream.status() != QDataStream::Ok) {
            return;
        }
        candidate.color.red = red;
        candidate.color.green = green;
        candidate.color.blue = blue;
        candidate.color.tolerance = tolerance;
        candidate.pages = pages;
        candidate.bands = bands;
        quint32 exampleCount = 0;
        stream >> exampleCount;
        if (stream.status() != QDataStream::Ok || exampleCount > 256) {
            return;
        }
        candidate.examples.reserve(int(exampleCount));
        for (quint32 example = 0; example < exampleCount; ++example) {
            qint32 page = 0;
            stream >> page;
            if (stream.status() != QDataStream::Ok) {
                return;
            }
            candidate.examples.append(page);
        }
        candidates.append(candidate);
    }

    quint8 asked = 0;
    stream >> asked;
    if (stream.status() != QDataStream::Ok) {
        return;
    }

    state->background = background;
    state->backgroundCandidates = candidates;
    state->backgroundAsked = asked != 0;
}

QByteArray encodeRotations(const QVector<QPoint> &rotations)
{
    QByteArray data;
    QDataStream stream(&data, QIODevice::WriteOnly);
    stream.setVersion(QDataStream::Qt_6_0);
    stream << quint32(rotations.size());
    for (const QPoint &mark : rotations) {
        stream << qint32(mark.x()) << qint32(mark.y());
    }
    return data;
}

QVector<QPoint> decodeRotations(const QByteArray &data)
{
    QVector<QPoint> rotations;
    if (data.isEmpty()) {
        return rotations;
    }

    QDataStream stream(data);
    stream.setVersion(QDataStream::Qt_6_0);
    quint32 count = 0;
    stream >> count;
    if (stream.status() != QDataStream::Ok || count > kMaxMarks) {
        return rotations;
    }
    rotations.reserve(int(count));
    for (quint32 index = 0; index < count; ++index) {
        qint32 page = 0;
        qint32 row = 0;
        stream >> page >> row;
        if (stream.status() != QDataStream::Ok) {
            return QVector<QPoint>();
        }
        rotations.append(QPoint(page, row));
    }
    return rotations;
}

QByteArray encodeForcedSplits(const QVector<QPoint> &splits)
{
    QByteArray data;
    QDataStream stream(&data, QIODevice::WriteOnly);
    stream.setVersion(QDataStream::Qt_6_0);
    stream << kSplitsMagic << quint32(kSlicingVersion) << quint32(splits.size());
    for (const QPoint &mark : splits) {
        stream << qint32(mark.x()) << qint32(mark.y());
    }
    return data;
}

QVector<QPoint> decodeForcedSplits(const QByteArray &data)
{
    QVector<QPoint> splits;
    if (data.isEmpty()) {
        return splits;
    }

    QDataStream stream(data);
    stream.setVersion(QDataStream::Qt_6_0);
    quint32 magic = 0;
    quint32 version = 0;
    quint32 count = 0;
    stream >> magic >> version >> count;
    if (stream.status() != QDataStream::Ok || magic != kSplitsMagic ||
        version != quint32(kSlicingVersion) || count > kMaxMarks) {
        return splits;
    }
    splits.reserve(int(count));
    for (quint32 index = 0; index < count; ++index) {
        qint32 page = 0;
        qint32 row = 0;
        stream >> page >> row;
        if (stream.status() != QDataStream::Ok) {
            return QVector<QPoint>();
        }
        splits.append(QPoint(page, row));
    }
    return splits;
}

QByteArray encodeTransforms(const QVector<TransformMark> &transforms)
{
    QByteArray data;
    QDataStream stream(&data, QIODevice::WriteOnly);
    stream.setVersion(QDataStream::Qt_6_0);
    stream << kTransformMagic << kTransformVersion << quint32(transforms.size());
    for (const TransformMark &mark : transforms) {
        stream << qint32(mark.page) << qint32(mark.row) << quint8(mark.transform & 7);
    }
    return data;
}

QVector<TransformMark> decodeTransforms(const QByteArray &data)
{
    QVector<TransformMark> transforms;
    if (data.isEmpty()) {
        return transforms;
    }

    QDataStream stream(data);
    stream.setVersion(QDataStream::Qt_6_0);
    quint32 magic = 0;
    stream >> magic;
    if (stream.status() != QDataStream::Ok) {
        return transforms;
    }
    if (magic != kTransformMagic) {
        // A blob from before the eight orientations: every mark was a clockwise
        // quarter turn. The old layout is a count followed by (page, row) pairs.
        for (const QPoint &point : decodeRotations(data)) {
            TransformMark mark;
            mark.page = point.x();
            mark.row = point.y();
            mark.transform = 1;
            transforms.append(mark);
        }
        return transforms;
    }

    quint32 version = 0;
    quint32 count = 0;
    stream >> version >> count;
    if (stream.status() != QDataStream::Ok || version != kTransformVersion || count > kMaxMarks) {
        return transforms;
    }
    transforms.reserve(int(count));
    for (quint32 index = 0; index < count; ++index) {
        qint32 page = 0;
        qint32 row = 0;
        quint8 transform = 0;
        stream >> page >> row >> transform;
        if (stream.status() != QDataStream::Ok) {
            return QVector<TransformMark>();
        }
        TransformMark mark;
        mark.page = page;
        mark.row = row;
        mark.transform = quint8(transform & 7);
        transforms.append(mark);
    }
    return transforms;
}

State stateForRescan(const State &state)
{
    State rescan = state;
    // The version is the switch `adoptWebtoonState` reads: another value is what
    // drops the stored content and the seams on the next open.
    rescan.analysisVersion = 0;
    rescan.complete = false;
    // A seam is measured, not answered: it is sampled again. The reader's own
    // answers live in `seamOverrides` and stay.
    rescan.joins.clear();
    rescan.cutAnchors.clear();
    return rescan;
}

} // namespace Webtoon

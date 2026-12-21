#include "webtoon/webtoon_cache.h"
#include "webtoon/webtoon_detector.h"
#include "webtoon/webtoon_measurement_log.h"

#include <QCoreApplication>
#include <QDataStream>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QtTest>

using namespace Webtoon;

namespace {

QString comicPath(const QTemporaryDir &dir)
{
    return dir.filePath(QStringLiteral("book.cbz"));
}

// A state with `pages` sized pages and nothing measured: the shape the reader
// holds before the sweep.
State blankState(int pages);

void resetContent(State *state)
{
    const int pages = state->sizes.size();
    state->contentMeasured = QVector<bool>(pages, false);
    state->bands = QVector<QVector<EmptyBand>>(pages);
    state->quiet = QVector<QVector<quint8>>(pages);
    state->dominant = QVector<QVector<quint8>>(pages);
    state->dominantPair = QVector<QVector<quint8>>(pages);
    state->neutral = QVector<QVector<quint8>>(pages);
    state->balloons = QVector<QVector<TextRegion>>(pages);
    state->textLines = QVector<QVector<TextRegion>>(pages);
    state->structure = QVector<QVector<quint8>>(pages);
    state->paper = QVector<QVector<quint8>>(pages);
    state->fill = QVector<QVector<quint8>>(pages);
    state->tone = QVector<quint32>(pages, 0);
    state->toneShare = QVector<QVector<quint8>>(pages);
    state->ink = QVector<QVector<quint8>>(pages);
    state->inkBins = QVector<QVector<quint16>>(pages);
    state->inkScale = QVector<qreal>(pages, 0.0);
    state->borderRows = QVector<QVector<int>>(pages);
    state->frameInk = QVector<QVector<quint8>>(pages);
}

State blankState(int pages)
{
    State state;
    state.decided = true;
    state.webtoon = true;
    state.complete = true;
    state.analysisVersion = kAnalysisVersion;
    for (int page = 0; page < pages; ++page) {
        state.sizes.append(QSize(300, 2000));
    }
    state.joins = QVector<qint8>(qMax(0, pages - 1), -1);
    resetContent(&state);
    return state;
}

EmptyBand bandAt(int top, int bottom)
{
    EmptyBand band;
    band.top = top;
    band.bottom = bottom;
    band.red = 250;
    band.green = 249;
    band.blue = 248;
    band.drift = 3;
    band.neutral = 70;
    band.profile = QVector<quint8> { 10, 20 };
    return band;
}

} // namespace

class WebtoonMeasurementLogTest : public QObject
{
    Q_OBJECT

private slots:
    void aPageAndASeamComeBackFromTheLog();
    void theNewestRecordOfAPageWins();
    void aRecordCutShortLeavesTheWholeOnesReadable();
    void anotherAnalysisVersionIsNotRead();
    void aRemovedLogIsGone();
    void aBookWithoutAPageIsNotLogged();
    void anAppendKeepsTheFolderBounded();
};

void WebtoonMeasurementLogTest::aPageAndASeamComeBackFromTheLog()
{
    // Given a sweep that measured page 1 and the seam above it,
    // When the log is read by the next run,
    // Then the page's measurement and the seam answer are there, and the pages
    // nobody measured are still unmeasured.
    QTemporaryDir dir;
    const QString comic = comicPath(dir);
    State source = blankState(3);
    source.contentMeasured[1] = true;
    source.bands[1].append(bandAt(300, 600));
    source.quiet[1] = QVector<quint8> { 5, 6, 7 };
    source.ink[1] = QVector<quint8> { 9, 8 };
    TextRegion line;
    line.top = 400;
    line.bottom = 420;
    source.textLines[1].append(line);
    source.tone[1] = 12;
    source.inkScale[1] = 2.5;
    source.joins[1] = 1;

    MeasurementLog writer;
    QVERIFY(writer.open(comic, 3));
    QVERIFY(writer.append(source, QSet<int> { 1 }, QSet<int> { 1 }));

    State loaded = blankState(3);
    MeasurementLog reader;
    QVERIFY(reader.open(comic, 3));
    QCOMPARE(reader.load(&loaded), 2);

    QVERIFY(loaded.contentMeasured.at(1));
    QVERIFY(!loaded.contentMeasured.at(0));
    QCOMPARE(loaded.bands.at(1).size(), 1);
    QCOMPARE(loaded.bands.at(1).first().top, 300);
    QCOMPARE(loaded.bands.at(1).first().bottom, 600);
    QCOMPARE(loaded.bands.at(1).first().red, quint8(250));
    QCOMPARE(loaded.bands.at(1).first().profile, QVector<quint8>({ 10, 20 }));
    QCOMPARE(loaded.quiet.at(1), QVector<quint8>({ 5, 6, 7 }));
    QCOMPARE(loaded.ink.at(1), QVector<quint8>({ 9, 8 }));
    QCOMPARE(loaded.textLines.at(1).size(), 1);
    QCOMPARE(loaded.textLines.at(1).first().top, 400);
    QCOMPARE(loaded.tone.at(1), quint32(12));
    QCOMPARE(loaded.inkScale.at(1), qreal(2.5));
    QCOMPARE(int(loaded.joins.at(1)), 1);
}

void WebtoonMeasurementLogTest::theNewestRecordOfAPageWins()
{
    QTemporaryDir dir;
    const QString comic = comicPath(dir);
    State source = blankState(2);
    source.contentMeasured[0] = true;
    source.bands[0].append(bandAt(100, 200));

    MeasurementLog log;
    QVERIFY(log.open(comic, 2));
    QVERIFY(log.append(source, QSet<int> { 0 }, QSet<int>()));

    source.bands[0] = QVector<EmptyBand> { bandAt(700, 800) };
    QVERIFY(log.append(source, QSet<int> { 0 }, QSet<int>()));

    State loaded = blankState(2);
    MeasurementLog reader;
    QVERIFY(reader.open(comic, 2));
    QCOMPARE(reader.load(&loaded), 2);
    QCOMPARE(loaded.bands.at(0).size(), 1);
    QCOMPARE(loaded.bands.at(0).first().top, 700);
}

void WebtoonMeasurementLogTest::aRecordCutShortLeavesTheWholeOnesReadable()
{
    // A session killed while a record was being written must not cost the pages
    // before it.
    QTemporaryDir dir;
    const QString comic = comicPath(dir);
    State source = blankState(2);
    source.contentMeasured[0] = true;
    source.bands[0].append(bandAt(100, 200));

    MeasurementLog log;
    QVERIFY(log.open(comic, 2));
    QVERIFY(log.append(source, QSet<int> { 0 }, QSet<int>()));

    // A page record whose header says 4096 bytes, with 10 of them written.
    QFile file(MeasurementLog::pathFor(comic));
    QVERIFY(file.open(QIODevice::WriteOnly | QIODevice::Append));
    QDataStream stream(&file);
    stream.setVersion(QDataStream::Qt_6_0);
    stream << quint8(1) << quint32(1) << quint32(4096);
    file.write(QByteArray(10, 'x'));
    file.close();

    State loaded = blankState(2);
    MeasurementLog reader;
    QVERIFY(reader.open(comic, 2));
    QCOMPARE(reader.load(&loaded), 1);
    QCOMPARE(loaded.bands.at(0).size(), 1);
    QVERIFY(!loaded.contentMeasured.at(1));
}

void WebtoonMeasurementLogTest::anotherAnalysisVersionIsNotRead()
{
    QTemporaryDir dir;
    const QString comic = comicPath(dir);
    QDir().mkpath(Cache::directory());

    // A header of another analysis: the rules that made the numbers changed, so
    // the records must not be read as this build's.
    QFile file(MeasurementLog::pathFor(comic));
    QVERIFY(file.open(QIODevice::WriteOnly | QIODevice::Truncate));
    QDataStream stream(&file);
    stream.setVersion(QDataStream::Qt_6_0);
    stream << quint32(0x594d4c31) << quint32(1) << quint32(kAnalysisVersion + 1) << quint32(kSlicingVersion)
           << quint32(2);
    file.close();

    State loaded = blankState(2);
    MeasurementLog reader;
    QVERIFY(reader.open(comic, 2));
    QCOMPARE(reader.load(&loaded), 0);
    QVERIFY(!loaded.contentMeasured.at(0));
}

void WebtoonMeasurementLogTest::aRemovedLogIsGone()
{
    QTemporaryDir dir;
    const QString comic = comicPath(dir);
    State source = blankState(1);
    source.contentMeasured[0] = true;
    source.bands[0].append(bandAt(10, 20));

    MeasurementLog log;
    QVERIFY(log.open(comic, 1));
    QVERIFY(log.append(source, QSet<int> { 0 }, QSet<int>()));
    QVERIFY(QFileInfo::exists(MeasurementLog::pathFor(comic)));

    MeasurementLog::remove(comic);
    QVERIFY(!QFileInfo::exists(MeasurementLog::pathFor(comic)));

    State loaded = blankState(1);
    QCOMPARE(log.load(&loaded), 0);
}

void WebtoonMeasurementLogTest::aBookWithoutAPageIsNotLogged()
{
    QTemporaryDir dir;
    MeasurementLog log;
    QVERIFY(!log.open(comicPath(dir), 0));
    QVERIFY(!log.append(blankState(1), QSet<int> { 0 }, QSet<int>()));
}

void WebtoonMeasurementLogTest::anAppendKeepsTheFolderBounded()
{
    // Given a log this book already has and a cache folder that has since
    // collected far more logs than it may keep,
    // When one more append succeeds,
    // Then the folder is trimmed to its limit and this book's log survives.
    QTemporaryDir dir;
    const QString comic = comicPath(dir);
    const QString cache = Cache::directory();
    QVERIFY(QDir().mkpath(cache));

    MeasurementLog log;
    QVERIFY(log.open(comic, 2));
    QVERIFY(log.append(blankState(2), QSet<int> { 0 }, QSet<int>()));

    // Older logs, the way a reader who opened many books would leave them.
    const QDateTime old = QDateTime::currentDateTime().addDays(-2);
    for (int index = 0; index < 210; ++index) {
        QFile stale(QDir(cache).filePath(QStringLiteral("stale-%1.measure").arg(index)));
        QVERIFY(stale.open(QIODevice::WriteOnly | QIODevice::Truncate));
        stale.write("old");
        QVERIFY(stale.setFileTime(old.addSecs(index), QFileDevice::FileModificationTime));
        stale.close();
    }

    State second = blankState(2);
    second.contentMeasured[1] = true;
    QVERIFY(log.append(second, QSet<int> { 1 }, QSet<int>()));

    const int kept = int(QDir(cache).entryList(QStringList { QStringLiteral("*.measure") }, QDir::Files).size());
    QVERIFY2(kept <= 200, qPrintable(QStringLiteral("logs kept: %1").arg(kept)));
    QVERIFY(QFileInfo::exists(MeasurementLog::pathFor(comic)));
}

int main(int argc, char *argv[])
{
    // Before the application: the cache directory of the log lives under the
    // test location, never under the reader's own.
    QStandardPaths::setTestModeEnabled(true);
    QCoreApplication app(argc, argv);
    app.setApplicationName(QStringLiteral("yacreader-measurement-log-test"));
    app.setOrganizationName(QStringLiteral("YACReader"));
    WebtoonMeasurementLogTest test;
    return QTest::qExec(&test, argc, argv);
}

#include "main.moc"

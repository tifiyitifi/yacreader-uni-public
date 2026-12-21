#include "version.h"
#include "webtoon/webtoon_sidecar.h"
#include "webtoon/webtoon_state.h"

#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSet>
#include <QTemporaryDir>
#include <QtTest>

using namespace Webtoon;
using namespace Webtoon::Sidecar;

namespace {

// A comic file whose first rows are not blank, so the identity has something to
// hash. The path is absolute, like the one the reader has.
QString writeComic(const QTemporaryDir &dir, const QString &name, int bytes = 4096)
{
    QFile file(dir.filePath(name));
    if (!file.open(QIODevice::WriteOnly)) {
        return QString();
    }
    file.write(QByteArray(bytes, 'x'));
    file.close();
    return dir.filePath(name);
}

State sampleState()
{
    State state;
    state.decided = true;
    state.webtoon = true;
    state.complete = true;
    state.analysisVersion = 22;
    state.sizes = { QSize(800, 4000), QSize(800, 5000), QSize(800, 3000) };
    state.joins = { 1, 0 };
    state.seamOverrides = { 0, -1 };
    state.forcedSplits = { QPoint(2, 1500) };
    state.manualJoins = { QPoint(1, 0) };
    UserCut userCut;
    userCut.page = 2;
    userCut.row = 1200;
    state.userMarks.cuts = { userCut };
    UserDiscard userDiscard;
    userDiscard.page = 1;
    userDiscard.top = 100;
    userDiscard.bottom = 300;
    state.userMarks.discards = { userDiscard };
    state.userMarks.unfolds = { UserUnfold { 1, 900 }, UserUnfold { 2, 700 } };
    TransformMark rotation;
    rotation.page = 0;
    rotation.row = 0;
    rotation.transform = 2;
    state.rotations = { rotation };
    state.cutAnchors = { 1 };
    BackgroundColor kept;
    kept.red = 250;
    kept.green = 248;
    kept.blue = 244;
    kept.tolerance = 9;
    state.background = { kept };
    BackgroundCandidate candidate;
    candidate.color = kept;
    candidate.pages = 2;
    candidate.bands = 3;
    candidate.examples = { 1, 3 };
    state.backgroundCandidates = { candidate };
    state.contentMeasured = { true, true, true };
    return state;
}

QVector<Cut> sampleCuts()
{
    Cut start;
    start.virtualPage = 1;
    start.rule = CutRule::Start;
    start.bands = { Slice { 0, 0, 2000 } };

    Cut joined;
    joined.virtualPage = 2;
    joined.rule = CutRule::Gap;
    joined.folded = true;
    joined.bands = { Slice { 0, 2000, 4000 }, Slice { 1, 0, 900 } };

    Cut seam;
    seam.virtualPage = 3;
    seam.rule = CutRule::Seam;
    seam.bands = { Slice { 1, 900, 5000 } };

    Cut last;
    last.virtualPage = 4;
    last.rule = CutRule::Gutter;
    last.bands = { Slice { 2, 0, 3000 } };

    return { start, joined, seam, last };
}

QVector<Rejection> sampleRejections()
{
    Rejection rejection;
    rejection.page = 2;
    rejection.row = 900;
    rejection.wantedPage = 2;
    rejection.wantedRow = 700;
    rejection.reason = CutReject::Text;
    return { rejection };
}

Settings sampleSettings()
{
    Settings settings;
    settings.gapMode = GapMode::Keep;
    settings.bandDrift = 4;
    settings.gapMarginMode = GapMarginMode::Percent;
    settings.gapMarginPixels = 7;
    settings.gapMarginPercent = 2.5;
    settings.pageAspect = 1.9;
    settings.minPanelAspect = 0.45;
    settings.widthTolerance = 0.01;
    settings.dialogueOvershoot = 0.3;
    return settings;
}

// The smallest file this build accepts: one page, one cut, no marks.
QByteArray minimalJson()
{
    return QByteArrayLiteral(
            "{\"format\":\"yacreader-webtoon-cuts\",\"formatVersion\":1,"
            "\"generator\":{\"name\":\"YACReader\",\"version\":\"10.7.1\"},"
            "\"comic\":{\"fileName\":\"a.cbz\",\"size\":10,\"sha1\":\"0123\",\"pages\":1},"
            "\"versions\":{\"analysis\":22,\"content\":18,\"slicing\":30},"
            "\"kind\":{\"decided\":true,\"isWebtoon\":true,\"complete\":true},"
            "\"pages\":[{\"index\":0,\"width\":800,\"height\":1000}],"
            "\"cuts\":[{\"virtualPage\":1,\"bands\":[{\"page\":1,\"top\":0,\"bottom\":1000}],"
            "\"rule\":\"start\",\"folded\":false}],"
            "\"measurement\":null}");
}

QByteArray compact(const QJsonObject &object)
{
    return QJsonDocument(object).toJson(QJsonDocument::Compact);
}

} // namespace

class WebtoonSidecarTest : public QObject
{
    Q_OBJECT

private slots:
    void pathLivesNextToTheComic();
    void pathOfAFolderComicStaysOutsideIt();
    void identityFollowsTheFirstHalfMegabyteAndTheSize();
    void identityOfAFolderCountsItsFiles();
    void documentRoundTripsThroughJson();
    void jsonKeepsTheHeaderFirstAndTheCutsAboveTheMeasurement();
    void jsonCarriesNoAbsolutePath();
    void unknownMembersSurviveARewrite();
    void aMinimalFileIsReadable();
    void aFileWithoutUserMarksReadsThemAsEmpty();
    void unreadableFilesAreRejected_data();
    void unreadableFilesAreRejected();
    void measurementRidesInTheSameFileWhenAsked();
    void aHalfMeasuredBookStoresASnapshot();
    void stateFromRestoresPagesAndMarks();
    void aStoredTableIsAdoptedWithoutTheMeasurement();
    void aTableOfAnotherRuleIsNotAdopted();
    void theMachineSeamAnswerAndTheReadersStayApart();
    void aCancelledJoinSurvivesTheFile();
    void aRescanStateDropsTheMeasurement();
    void writeAndReadBackAValidDocument();
    void writeLeavesNoTemporaryFile();
    void aReplacedComicMakesTheFileStale();
    void aMissingFileIsReportedAsMissing();
    void everyRuleHasAName();
    void settingsRoundTrip();
};

void WebtoonSidecarTest::pathLivesNextToTheComic()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());

    const QString comic = writeComic(dir, "book a.cbz");
    QCOMPARE(pathFor(comic), QDir(dir.path()).filePath("book a.cbz.ywc.json"));

    // The whole name is part of the file name, so a cbz and a pdf in one folder
    // never read each other's cuts.
    const QString pdf = QDir(dir.path()).filePath("book a.pdf");
    QVERIFY(pathFor(pdf) != pathFor(comic));
    QCOMPARE(pathFor(pdf), pdf + QStringLiteral(".ywc.json"));

    // A name the file system accepts but a command line does not.
    const QString unicode = QDir(dir.path()).filePath(QStringLiteral("第一话 上.cbz"));
    QCOMPARE(pathFor(unicode), unicode + QStringLiteral(".ywc.json"));

    // The path of a comic that does not exist yet is still where its file will be.
    const QString future = QDir(dir.path()).filePath("book-c.cbz");
    QCOMPARE(pathFor(future), future + QStringLiteral(".ywc.json"));
}

void WebtoonSidecarTest::pathOfAFolderComicStaysOutsideIt()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString folder = dir.filePath("book-b");
    QVERIFY(QDir().mkpath(folder));
    QFile page(QDir(folder).filePath("001.jpg"));
    QVERIFY(page.open(QIODevice::WriteOnly));
    page.write(QByteArray(64, 'x'));
    page.close();

    // Never inside the folder: the page count and the cache key count its files.
    QCOMPARE(pathFor(folder), QDir(dir.path()).filePath("book-b.ywc.json"));
    QCOMPARE(describe(folder).fileName, QStringLiteral("book-b"));
}

void WebtoonSidecarTest::identityFollowsTheFirstHalfMegabyteAndTheSize()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString comic = writeComic(dir, "big.cbz", 600 * 1024);

    QCryptographicHash hash(QCryptographicHash::Sha1);
    QFile file(comic);
    QVERIFY(file.open(QIODevice::ReadOnly));
    hash.addData(file.read(512 * 1024));
    file.close();
    const QString expected = QString::fromLatin1(hash.result().toHex()) + QString::number(600 * 1024);
    QCOMPARE(identityFor(comic), expected);

    // A byte inside the hashed block changes the identity.
    QFile head(comic);
    QVERIFY(head.open(QIODevice::ReadWrite));
    QVERIFY(head.seek(100));
    head.putChar('\x01');
    head.close();
    QVERIFY(identityFor(comic) != expected);

    // A byte after it does not: this is the identity the library stores in
    // `comic_info.hash`, and the cut file uses the same one so the two can be
    // compared. A file changed only past its first half megabyte is a case the
    // library itself does not see.
    const QString stable = identityFor(comic);
    QFile tail(comic);
    QVERIFY(tail.open(QIODevice::ReadWrite));
    QVERIFY(tail.seek(600 * 1024 - 10));
    tail.putChar('\x02');
    tail.close();
    QCOMPARE(identityFor(comic), stable);
}

void WebtoonSidecarTest::identityOfAFolderCountsItsFiles()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString folder = dir.filePath("book-b");
    QVERIFY(QDir().mkpath(folder));

    QFile first(QDir(folder).filePath("001.jpg"));
    QVERIFY(first.open(QIODevice::WriteOnly));
    first.write(QByteArray(100, 'a'));
    first.close();
    QFile second(QDir(folder).filePath("002.jpg"));
    QVERIFY(second.open(QIODevice::WriteOnly));
    second.write(QByteArray(200, 'b'));
    second.close();

    const QString before = identityFor(folder);
    QCOMPARE(identityFor(folder), before);
    QCOMPARE(describe(folder).size, qint64(300));

    QFile extra(QDir(folder).filePath("003.jpg"));
    QVERIFY(extra.open(QIODevice::WriteOnly));
    extra.write(QByteArray(50, 'c'));
    extra.close();
    QVERIFY(identityFor(folder) != before);
}

void WebtoonSidecarTest::documentRoundTripsThroughJson()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString comic = writeComic(dir, "book-a.cbz");

    Document document = documentFrom(sampleState(), comic, sampleSettings(), sampleCuts(), sampleRejections(), true);
    document.savedAt = QDateTime::fromString(QStringLiteral("2026-11-15T20:00:00Z"), Qt::ISODate);
    QVERIFY(document.savedAt.isValid());

    const QByteArray json = toJson(document);
    Document parsed;
    QString error;
    QVERIFY2(fromJson(json, &parsed, &error), qPrintable(error));
    QVERIFY(json.contains("\"unfolds\""));

    QCOMPARE(parsed.comic.fileName, QStringLiteral("book-a.cbz"));
    QCOMPARE(parsed.comic.identity, document.comic.identity);
    QCOMPARE(parsed.comic.size, document.comic.size);
    QCOMPARE(parsed.generatorVersion, QString::fromLatin1(VERSION));
    QCOMPARE(parsed.savedAt, document.savedAt);
    QVERIFY(parsed.savedAt.timeSpec() == Qt::UTC);
    QVERIFY(parsed.decided);
    QVERIFY(parsed.webtoon);
    QVERIFY(parsed.complete);
    QCOMPARE(parsed.analysisVersion, 22);
    QCOMPARE(parsed.contentVersion, int(kContentVersion));
    QCOMPARE(parsed.slicingVersion, kSlicingVersion);
    QCOMPARE(parsed.pages, document.pages);

    QCOMPARE(parsed.cuts.size(), 4);
    QCOMPARE(parsed.cuts.at(0).virtualPage, 1);
    QCOMPARE(int(parsed.cuts.at(0).rule), int(CutRule::Start));
    QCOMPARE(parsed.cuts.at(1).bands.size(), 2);
    QCOMPARE(parsed.cuts.at(1).bands.at(1).sourcePage, 1);
    QCOMPARE(parsed.cuts.at(1).bands.at(1).top, 0);
    QCOMPARE(parsed.cuts.at(1).bands.at(1).bottom, 900);
    QCOMPARE(int(parsed.cuts.at(1).rule), int(CutRule::Gap));
    QVERIFY(parsed.cuts.at(1).folded);
    QCOMPARE(int(parsed.cuts.at(3).rule), int(CutRule::Gutter));

    QCOMPARE(parsed.rejected.size(), 1);
    QCOMPARE(parsed.rejected.at(0).page, 2);
    QCOMPARE(parsed.rejected.at(0).row, 900);
    QCOMPARE(parsed.rejected.at(0).wantedRow, 700);
    QCOMPARE(int(parsed.rejected.at(0).reason), int(CutReject::Text));

    QCOMPARE(parsed.seams.size(), 1);
    QCOMPARE(parsed.seams.at(0).page, 1);
    QCOMPARE(int(parsed.seams.at(0).value), 0);
    QCOMPARE(parsed.forcedSplits, document.forcedSplits);
    QCOMPARE(parsed.manualJoins, document.manualJoins);
    QVERIFY(parsed.userMarks == document.userMarks);
    QCOMPARE(parsed.userMarks.cuts.size(), 1);
    QCOMPARE(parsed.userMarks.discards.size(), 1);
    QCOMPARE(parsed.userMarks.unfolds.size(), 2);
    QCOMPARE(parsed.rotations.size(), 1);
    QCOMPARE(int(parsed.rotations.at(0).page), 0);
    QCOMPARE(int(parsed.rotations.at(0).transform), 2);
    QCOMPARE(parsed.cutAnchors, document.cutAnchors);
    QCOMPARE(parsed.background.size(), 1);
    QCOMPARE(parsed.background.at(0).tolerance, 9);
    QCOMPARE(parsed.backgroundCandidates.size(), 1);
    QCOMPARE(parsed.backgroundCandidates.at(0).examples, QVector<int>({ 1, 3 }));

    // Writing what was read gives the same bytes: a diff of two saves of one book
    // only shows the data that changed.
    QCOMPARE(toJson(parsed), json);
}

void WebtoonSidecarTest::jsonKeepsTheHeaderFirstAndTheCutsAboveTheMeasurement()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString comic = writeComic(dir, "book-a.cbz");
    const Document document =
            documentFrom(sampleState(), comic, sampleSettings(), sampleCuts(), sampleRejections(), true);
    const QByteArray json = toJson(document);

    // A file that opens with its format and its rules is a file a person can
    // recognize; alphabetical key order would have started with "background".
    QVERIFY(json.startsWith("{\n  \"format\": \"yacreader-webtoon-cuts\",\n  \"formatVersion\": 1,\n"));
    QVERIFY(json.contains("\n  \"_readme\": "));

    const auto order = [&json](const char *member) {
        return json.indexOf(QByteArray("\n  \"") + QByteArray(member) + QByteArray("\":"));
    };
    QVERIFY(order("settings") < order("kind"));
    QVERIFY(order("kind") < order("pages"));
    QVERIFY(order("pages") < order("cuts"));
    QVERIFY(order("cuts") < order("rejected"));
    QVERIFY(order("rejected") < order("marks"));
    QVERIFY(order("marks") < order("background"));
    QVERIFY(order("background") < order("measurement"));
    QVERIFY(order("measurement") < order("savedAt"));
    QVERIFY(json.endsWith("\n}\n"));
}

void WebtoonSidecarTest::jsonCarriesNoAbsolutePath()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString comic = writeComic(dir, "book-a.cbz");
    const Document document =
            documentFrom(sampleState(), comic, sampleSettings(), sampleCuts(), sampleRejections(), true);
    const QByteArray json = toJson(document);

    // The file is meant to travel: a path from this machine would be wrong on the
    // next one and would leak the folder it was read from.
    QVERIFY(!json.contains(dir.path().toUtf8()));
    QVERIFY(!json.contains(":\\"));
    QVERIFY(!json.contains("/home/"));
    QVERIFY(!json.contains("/Users/"));
    QVERIFY(json.contains("\"fileName\": \"book-a.cbz\""));
}

void WebtoonSidecarTest::unknownMembersSurviveARewrite()
{
    QJsonObject object = QJsonDocument::fromJson(minimalJson()).object();
    object.insert(QStringLiteral("futureThing"), QJsonObject { { QStringLiteral("a"), 1 } });

    Document parsed;
    QString error;
    QVERIFY2(fromJson(compact(object), &parsed, &error), qPrintable(error));
    QVERIFY(parsed.extra.contains(QStringLiteral("futureThing")));

    // A newer build's member is written back, so opening the book here and saving
    // it again does not cost what that build stored.
    const QByteArray rewritten = toJson(parsed);
    QVERIFY(rewritten.contains("\"futureThing\": {\"a\":1}"));

    Document again;
    QVERIFY2(fromJson(rewritten, &again, &error), qPrintable(error));
    QVERIFY(again.extra.contains(QStringLiteral("futureThing")));
}

void WebtoonSidecarTest::aMinimalFileIsReadable()
{
    Document parsed;
    QString error;
    QVERIFY2(fromJson(minimalJson(), &parsed, &error), qPrintable(error));
    QCOMPARE(parsed.comic.fileName, QStringLiteral("a.cbz"));
    QCOMPARE(parsed.pages.size(), 1);
    QCOMPARE(parsed.pages.at(0), QSize(800, 1000));
    QCOMPARE(parsed.cuts.size(), 1);
    QCOMPARE(parsed.cuts.at(0).bands.size(), 1);
    QVERIFY(parsed.measurement.isEmpty());
    // Sections the file leaves out are their default, not an error.
    QCOMPARE(int(parsed.settings.gapMode), int(GapMode::Compress));
    // A file written before the dialogue allowance travelled was cut with the
    // default one, because the reader never chose another.
    QCOMPARE(parsed.settings.dialogueOvershoot, 0.25);
    QVERIFY(parsed.seams.isEmpty());
    QVERIFY(parsed.machineSeams.isEmpty());
    QVERIFY(parsed.background.isEmpty());
    // A file written before `machineSeams` existed leaves the vector empty, so
    // the reader still falls back to its cache and samples the seams again.
    QVERIFY(stateFrom(parsed).joins.isEmpty());
}

void WebtoonSidecarTest::aFileWithoutUserMarksReadsThemAsEmpty()
{
    Document parsed;
    QString error;
    QVERIFY2(fromJson(minimalJson(), &parsed, &error), qPrintable(error));
    QVERIFY(parsed.userMarks.isEmpty());
}

void WebtoonSidecarTest::unreadableFilesAreRejected_data()
{
    QTest::addColumn<QByteArray>("document");

    const QJsonObject base = QJsonDocument::fromJson(minimalJson()).object();

    QTest::newRow("empty") << QByteArray();
    QTest::newRow("not json") << QByteArray("{ oops");

    {
        QJsonObject object = base;
        object.insert(QStringLiteral("format"), QStringLiteral("some-other-tool"));
        QTest::newRow("another tool") << compact(object);
    }
    {
        QJsonObject object = base;
        object.insert(QStringLiteral("formatVersion"), 2);
        QTest::newRow("newer format") << compact(object);
    }
    {
        QJsonObject object = base;
        object.remove(QStringLiteral("formatVersion"));
        QTest::newRow("no format version") << compact(object);
    }
    {
        QJsonObject object = base;
        object.remove(QStringLiteral("pages"));
        QTest::newRow("no pages") << compact(object);
    }
    {
        QJsonObject object = base;
        object.insert(QStringLiteral("pages"), QJsonArray());
        QTest::newRow("empty pages") << compact(object);
    }
    {
        QJsonObject object = base;
        QJsonArray pages = object.value(QStringLiteral("pages")).toArray();
        QJsonObject page = pages.at(0).toObject();
        page.insert(QStringLiteral("index"), 4);
        pages.replace(0, page);
        object.insert(QStringLiteral("pages"), pages);
        QTest::newRow("pages out of order") << compact(object);
    }
    {
        QJsonObject object = base;
        object.insert(QStringLiteral("comic"), QJsonObject());
        QTest::newRow("no comic") << compact(object);
    }
    {
        QJsonObject object = base;
        QJsonObject comic = object.value(QStringLiteral("comic")).toObject();
        comic.insert(QStringLiteral("pages"), 7);
        object.insert(QStringLiteral("comic"), comic);
        QTest::newRow("page count disagrees") << compact(object);
    }
    {
        QJsonObject object = base;
        QJsonArray cuts = object.value(QStringLiteral("cuts")).toArray();
        QJsonObject cut = cuts.at(0).toObject();
        cut.insert(QStringLiteral("virtualPage"), 3);
        cuts.replace(0, cut);
        object.insert(QStringLiteral("cuts"), cuts);
        QTest::newRow("cuts out of order") << compact(object);
    }
    {
        QJsonObject object = base;
        QJsonArray cuts = object.value(QStringLiteral("cuts")).toArray();
        QJsonObject cut = cuts.at(0).toObject();
        cut.insert(QStringLiteral("rule"), QStringLiteral("zigzag"));
        cuts.replace(0, cut);
        object.insert(QStringLiteral("cuts"), cuts);
        QTest::newRow("unknown rule") << compact(object);
    }
    {
        QJsonObject object = base;
        QJsonArray cuts = object.value(QStringLiteral("cuts")).toArray();
        QJsonObject cut = cuts.at(0).toObject();
        QJsonArray bands = cut.value(QStringLiteral("bands")).toArray();
        QJsonObject band = bands.at(0).toObject();
        band.insert(QStringLiteral("bottom"), 0);
        bands.replace(0, band);
        cut.insert(QStringLiteral("bands"), bands);
        cuts.replace(0, cut);
        object.insert(QStringLiteral("cuts"), cuts);
        QTest::newRow("reversed band") << compact(object);
    }
    {
        QJsonObject object = base;
        QJsonArray cuts = object.value(QStringLiteral("cuts")).toArray();
        QJsonObject cut = cuts.at(0).toObject();
        QJsonArray bands = cut.value(QStringLiteral("bands")).toArray();
        QJsonObject band = bands.at(0).toObject();
        band.insert(QStringLiteral("page"), 4);
        bands.replace(0, band);
        cut.insert(QStringLiteral("bands"), bands);
        cuts.replace(0, cut);
        object.insert(QStringLiteral("cuts"), cuts);
        QTest::newRow("band outside the file") << compact(object);
    }
    {
        QJsonObject object = base;
        QJsonArray cuts = object.value(QStringLiteral("cuts")).toArray();
        QJsonObject cut = cuts.at(0).toObject();
        cut.insert(QStringLiteral("bands"), QJsonArray());
        cuts.replace(0, cut);
        object.insert(QStringLiteral("cuts"), cuts);
        QTest::newRow("cut with no band") << compact(object);
    }
    {
        QJsonObject object = base;
        QJsonObject measurement;
        measurement.insert(QStringLiteral("encoding"), QStringLiteral("base64"));
        measurement.insert(QStringLiteral("contentVersion"), 18);
        measurement.insert(QStringLiteral("bytes"), 3);
        measurement.insert(QStringLiteral("data"),
                           QString::fromLatin1(QByteArray("four").toBase64()));
        object.insert(QStringLiteral("measurement"), measurement);
        QTest::newRow("measurement size disagrees") << compact(object);
    }
}

void WebtoonSidecarTest::unreadableFilesAreRejected()
{
    QFETCH(QByteArray, document);

    Document parsed;
    QString error;
    QVERIFY(!fromJson(document, &parsed, &error));
    QVERIFY(!error.isEmpty());
}

void WebtoonSidecarTest::measurementRidesInTheSameFileWhenAsked()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString comic = writeComic(dir, "book-a.cbz");

    const State state = sampleState();
    const QByteArray blob = encodeContent(state);
    QVERIFY(!blob.isEmpty());

    const Document document =
            documentFrom(state, comic, sampleSettings(), sampleCuts(), sampleRejections(), true);
    QCOMPARE(document.measurement, blob);

    const QByteArray json = toJson(document);
    QVERIFY(json.contains("\n  \"measurement\": {\n"));
    QVERIFY(json.contains("\"encoding\": \"base64\""));
    QVERIFY(json.contains(blob.toBase64()));

    Document parsed;
    QString error;
    QVERIFY2(fromJson(json, &parsed, &error), qPrintable(error));
    QCOMPARE(parsed.measurement, blob);

    // The measurement survives as the same bytes the database and the cache hold,
    // so a file opened elsewhere does not have to read the archive again.
    const State restored = stateFrom(parsed);
    QCOMPARE(restored.sizes, state.sizes);
    QVERIFY(restored.contentComplete());
    QCOMPARE(encodeContent(restored), blob);
}

void WebtoonSidecarTest::aHalfMeasuredBookStoresASnapshot()
{
    // Given a book whose pages and layer are known and whose content is only half
    // measured, When the file is written without a cut table, Then the snapshot is
    // readable, says it is not complete, and carries what the next reader resumes
    // from (I20, 0060).
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString comic = writeComic(dir, "book-a.cbz");

    State state = sampleState();
    state.contentMeasured = { true, false, true };
    // The shapes are all known; the table is not written, because the book is not
    // finished.
    const Document document = documentFrom(state, comic, sampleSettings(), { }, { }, true);
    QVERIFY(document.cuts.isEmpty());
    QVERIFY(!document.complete);
    QCOMPARE(document.pages, state.sizes);
    QVERIFY(!document.machineSeams.isEmpty());
    // The blob is the 26 MB the whole book costs: a half-measured book does not
    // write it, however the box is set.
    QVERIFY(document.measurement.isEmpty());
    QVERIFY(toJson(document).contains("\"measurement\": null"));

    // The file is a valid one: the next open takes the pages, the seams and the
    // layer and resumes the sweep instead of starting from nothing.
    Document parsed;
    QString error;
    QVERIFY2(fromJson(toJson(document), &parsed, &error), qPrintable(error));
    QVERIFY(!parsed.complete);
    QVERIFY(parsed.cuts.isEmpty());
    const State restored = stateFrom(parsed);
    QCOMPARE(restored.sizes, state.sizes);
    QVERIFY(!restored.contentComplete());
    QVERIFY(restored.userMarks == state.userMarks);
    QCOMPARE(restored.joins, state.joins);
}

void WebtoonSidecarTest::stateFromRestoresPagesAndMarks()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString comic = writeComic(dir, "book-a.cbz");
    const State state = sampleState();
    const Document document =
            documentFrom(state, comic, sampleSettings(), sampleCuts(), sampleRejections(), false);

    const State restored = stateFrom(document);
    QCOMPARE(restored.sizes, state.sizes);
    QVERIFY(restored.decided);
    QVERIFY(restored.webtoon);
    QVERIFY(restored.complete);
    QCOMPARE(restored.seamOverrides, state.seamOverrides);
    QCOMPARE(restored.forcedSplits, state.forcedSplits);
    QCOMPARE(restored.manualJoins, state.manualJoins);
    QVERIFY(restored.userMarks == state.userMarks);
    QCOMPARE(restored.cutAnchors, state.cutAnchors);
    QCOMPARE(restored.rotations.size(), 1);
    QCOMPARE(int(restored.rotations.at(0).page), 0);
    QCOMPARE(int(restored.rotations.at(0).row), 0);
    QCOMPARE(int(restored.rotations.at(0).transform), 2);
    QCOMPARE(restored.background.size(), 1);
    QCOMPARE(restored.background.at(0).red, 250);
    QCOMPARE(restored.backgroundCandidates.size(), 1);
    QCOMPARE(restored.backgroundCandidates.at(0).examples, QVector<int>({ 1, 3 }));

    // The measurement is what the file did not carry; everything else came back.
    QVERIFY(!restored.contentComplete());
    // The machine's own seam answer is data too: it is stored beside the reader's
    // mark, so a reader's `1` can be told from a confirmation (I22).
    QCOMPARE(restored.joins, state.joins);
}

void WebtoonSidecarTest::aStoredTableIsAdoptedWithoutTheMeasurement()
{
    // Given a book written by another run of the program: its pages, its cut
    // table and no measurement blob,
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString comic = writeComic(dir, "book-a.cbz");
    const State state = sampleState();
    const Document document =
            documentFrom(state, comic, sampleSettings(), sampleCuts(), sampleRejections(), false);
    QVERIFY(document.measurement.isEmpty());

    // When the file is read back,
    const State restored = stateFrom(document);

    // Then the table it carried is offered as the table to show, bands and rules
    // whole, while the measurement is still absent (I27).
    QVERIFY(restored.hasTable());
    QCOMPARE(restored.table.size(), 4);
    QCOMPARE(restored.table.at(0).bands.size(), 1);
    QCOMPARE(restored.table.at(0).bands.at(0).sourcePage, 0);
    QCOMPARE(restored.table.at(0).bands.at(0).top, 0);
    QCOMPARE(restored.table.at(0).bands.at(0).bottom, 2000);
    QCOMPARE(restored.table.at(1).bands.size(), 2);
    QCOMPARE(restored.table.at(1).bands.at(1).sourcePage, 1);
    QCOMPARE(restored.table.at(1).bands.at(1).bottom, 900);
    QCOMPARE(restored.table.at(3).bands.at(0).sourcePage, 2);
    QCOMPARE(restored.tableOrigins.size(), 4);
    QCOMPARE(int(restored.tableOrigins.at(1).rule), int(CutRule::Gap));
    QVERIFY(restored.tableOrigins.at(1).folded);

    // The settings the table was cut with travel with it: a table of another page
    // height is a table of another book.
    QCOMPARE(restored.tableSettings.maxPageAspect, 1.9);
    QCOMPARE(restored.tableSettings.minPanelAspect, 0.45);
    QVERIFY(restored.tableSettings.gapMode == GapMode::Keep);
    QCOMPARE(restored.tableSettings.dialogueOvershoot, 0.3);

    // The measurement is what the file did not carry, and it is not a reason to
    // drop the table.
    QVERIFY(!restored.contentComplete());
}

void WebtoonSidecarTest::aTableOfAnotherRuleIsNotAdopted()
{
    // Given a file whose table was cut by another slicing rule,
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString comic = writeComic(dir, "book-a.cbz");
    const State state = sampleState();
    Document document = documentFrom(state, comic, sampleSettings(), sampleCuts(), sampleRejections(), false);
    document.slicingVersion = kSlicingVersion - 1;

    // When it is read back,
    const State restored = stateFrom(document);

    // Then the table is not offered: the rows name another drawing, the same
    // reason a slicing-version bump drops the reader's own cuts. The rest of the
    // file is still read.
    QVERIFY(!restored.hasTable());
    QVERIFY(restored.table.isEmpty());
    QCOMPARE(restored.sizes, state.sizes);
    QVERIFY(restored.decided);
}

void WebtoonSidecarTest::theMachineSeamAnswerAndTheReadersStayApart()
{
    // Given a book where the machine joined one seam and the reader broke it,
    // When the file is written and read back,
    // Then the machine's verdict and the reader's mark are both there, as two
    // separate answers.
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString comic = writeComic(dir, "book-a.cbz");

    State state = sampleState();
    state.joins = { 1, 0 };
    state.seamOverrides = { 0, -1 };
    const Document document =
            documentFrom(state, comic, sampleSettings(), sampleCuts(), sampleRejections(), false);
    const QByteArray json = toJson(document);
    QVERIFY(json.contains("\"machineSeams\""));

    Document parsed;
    QString error;
    QVERIFY2(fromJson(json, &parsed, &error), qPrintable(error));
    QCOMPARE(parsed.machineSeams.size(), 2);
    QCOMPARE(parsed.machineSeams.at(0).page, 1);
    QCOMPARE(int(parsed.machineSeams.at(0).value), 1);
    QCOMPARE(parsed.machineSeams.at(1).page, 2);
    QCOMPARE(int(parsed.machineSeams.at(1).value), 0);
    QCOMPARE(parsed.seams.size(), 1);
    QCOMPARE(int(parsed.seams.at(0).value), 0);

    const State restored = stateFrom(parsed);
    QCOMPARE(restored.joins, state.joins);
    QCOMPARE(restored.seamOverrides, state.seamOverrides);
}

void WebtoonSidecarTest::aCancelledJoinSurvivesTheFile()
{
    // Given a book whose seam the measurement joined and the reader cancelled,
    // When the state is written with its measurement and read back,
    // Then the reader's mark is still there, and so is the machine's verdict:
    // the two are separate answers, neither one overwrites the other.
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString comic = writeComic(dir, "book-a.cbz");

    State state = sampleState();
    state.seamOverrides = { 0, -1 };

    const Document document =
            documentFrom(state, comic, sampleSettings(), sampleCuts(), sampleRejections(), true);
    Document parsed;
    QString error;
    QVERIFY2(fromJson(toJson(document), &parsed, &error), qPrintable(error));

    const State restored = stateFrom(parsed);
    QCOMPARE(restored.seamOverrides, QVector<qint8>({ 0, -1 }));
    QCOMPARE(restored.joins, QVector<qint8>({ 1, 0 }));
}

void WebtoonSidecarTest::aRescanStateDropsTheMeasurement()
{
    // A re-measure forgets where the pages were cut and keeps every mark the
    // reader placed. The state it writes is the one both stores take, so this is
    // the point where "the layer survives a rescan" is true of the data, before
    // any window is involved.
    const State original = sampleState();
    const State rescan = stateForRescan(original);

    // The next open has to drop the stored content and sample the seams again;
    // the version is the switch it reads.
    QCOMPARE(rescan.analysisVersion, 0);
    QVERIFY(!rescan.complete);
    QVERIFY(rescan.joins.isEmpty());
    QVERIFY(rescan.cutAnchors.isEmpty());

    // The reader's own data stays exactly as it was.
    QCOMPARE(rescan.sizes, original.sizes);
    QVERIFY(rescan.userMarks == original.userMarks);
    QCOMPARE(rescan.manualJoins, original.manualJoins);
    QCOMPARE(rescan.seamOverrides, original.seamOverrides);
    QVERIFY(rescan.rotations == original.rotations);
    QCOMPARE(rescan.background.size(), original.background.size());
    QVERIFY(rescan.decided);
    QCOMPARE(rescan.webtoon, original.webtoon);

    // The measurement arrays stay in the state: the database's content blob is
    // also where it keeps the reader's joins and seam answers, and the sweep
    // overwrites them on the next open. `analysisVersion` is what stops them
    // being trusted, not this function.
    QCOMPARE(rescan.contentMeasured, original.contentMeasured);
}

void WebtoonSidecarTest::writeAndReadBackAValidDocument()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString comic = writeComic(dir, "book-a.cbz");
    const Document document =
            documentFrom(sampleState(), comic, sampleSettings(), sampleCuts(), sampleRejections(), true);

    QString error;
    QVERIFY2(write(comic, document, &error), qPrintable(error));
    QVERIFY(QFileInfo::exists(pathFor(comic)));

    Document loaded;
    error.clear();
    QCOMPARE(int(read(comic, &loaded, &error)), int(Status::Valid));
    QVERIFY2(error.isEmpty(), qPrintable(error));
    QCOMPARE(loaded.comic.fileName, QStringLiteral("book-a.cbz"));
    QCOMPARE(loaded.comic.identity, document.comic.identity);
    QCOMPARE(loaded.cuts.size(), 4);
    QCOMPARE(loaded.settings.gapMarginPixels, 7);
    QVERIFY(loaded.savedAt.isValid());

    // The file the app writes is plain JSON: a script reading it needs no
    // knowledge of the reader.
    QJsonParseError parseError;
    QFile file(pathFor(comic));
    QVERIFY(file.open(QIODevice::ReadOnly));
    const QJsonDocument parsed = QJsonDocument::fromJson(file.readAll(), &parseError);
    file.close();
    QCOMPARE(int(parseError.error), int(QJsonParseError::NoError));
    QVERIFY(parsed.isObject());
    QCOMPARE(parsed.object().value(QStringLiteral("format")).toString(),
             QString::fromLatin1(kFormatName));
}

void WebtoonSidecarTest::writeLeavesNoTemporaryFile()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString comic = writeComic(dir, "book-a.cbz");
    const Document document =
            documentFrom(sampleState(), comic, sampleSettings(), sampleCuts(), sampleRejections(), true);

    QString error;
    QVERIFY2(write(comic, document, &error), qPrintable(error));
    QVERIFY2(write(comic, document, &error), qPrintable(error));

    // A save writes a temporary file next to the target and renames it: after the
    // commit only the comic and its cut data are left.
    const QStringList entries = QDir(dir.path()).entryList(QDir::Files, QDir::Name);
    QCOMPARE(entries, QStringList({ QStringLiteral("book-a.cbz"), QStringLiteral("book-a.cbz.ywc.json") }));
}

void WebtoonSidecarTest::aReplacedComicMakesTheFileStale()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString comic = writeComic(dir, "book-a.cbz");
    const Document document =
            documentFrom(sampleState(), comic, sampleSettings(), sampleCuts(), sampleRejections(), true);

    QString error;
    QVERIFY2(write(comic, document, &error), qPrintable(error));

    // The reader replaces the book with another one: the cuts are no longer its
    // cuts, and the caller is told so instead of being handed a wrong page.
    QFile replaced(comic);
    QVERIFY(replaced.open(QIODevice::Append));
    replaced.write(QByteArray(16, 'y'));
    replaced.close();

    Document loaded;
    error.clear();
    QCOMPARE(int(read(comic, &loaded, &error)), int(Status::Stale));
    QVERIFY(!error.isEmpty());
}

void WebtoonSidecarTest::aMissingFileIsReportedAsMissing()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString comic = writeComic(dir, "book-a.cbz");

    Document loaded;
    QString error;
    QCOMPARE(int(read(comic, &loaded, &error)), int(Status::Missing));
    QVERIFY(error.isEmpty());
    QVERIFY(!QFileInfo::exists(dir.filePath("book-a.cbz.ywc.json")));
}

void WebtoonSidecarTest::everyRuleHasAName()
{
    const QVector<CutRule> rules { CutRule::Start, CutRule::Gap, CutRule::Height, CutRule::Seam, CutRule::Manual,
                                   CutRule::Dialogue, CutRule::Balloon, CutRule::Aspect, CutRule::HardBlank,
                                   CutRule::Grid, CutRule::GapAudit, CutRule::Gutter, CutRule::Step };
    QSet<QString> seen;
    for (const CutRule rule : rules) {
        const QString name = ruleName(rule);
        QVERIFY(!name.isEmpty());
        QVERIFY(name != QStringLiteral("unknown"));
        QVERIFY(!seen.contains(name));
        seen.insert(name);
        CutRule parsed = CutRule::Start;
        QVERIFY(ruleFromName(name, &parsed));
        QCOMPARE(int(parsed), int(rule));
    }
    CutRule unknown = CutRule::Start;
    QVERIFY(!ruleFromName(QStringLiteral("zigzag"), &unknown));

    const QVector<CutReject> reasons { CutReject::Fold, CutReject::Dialogue, CutReject::Thin, CutReject::Text,
                                       CutReject::Artwork, CutReject::NoGap };
    QSet<QString> seenReasons;
    for (const CutReject reason : reasons) {
        const QString name = rejectName(reason);
        QVERIFY(!name.isEmpty());
        QVERIFY(name != QStringLiteral("unknown"));
        QVERIFY(!seenReasons.contains(name));
        seenReasons.insert(name);
        CutReject parsed = CutReject::NoGap;
        QVERIFY(rejectFromName(name, &parsed));
        QCOMPARE(int(parsed), int(reason));
    }
    CutReject unknownReason = CutReject::NoGap;
    QVERIFY(!rejectFromName(QStringLiteral("zigzag"), &unknownReason));
}

void WebtoonSidecarTest::settingsRoundTrip()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString comic = writeComic(dir, "book-a.cbz");
    const Settings settings = sampleSettings();
    const Document document = documentFrom(sampleState(), comic, settings, sampleCuts(), sampleRejections(), false);

    Document parsed;
    QString error;
    QVERIFY2(fromJson(toJson(document), &parsed, &error), qPrintable(error));
    QCOMPARE(int(parsed.settings.gapMode), int(GapMode::Keep));
    QCOMPARE(int(parsed.settings.gapMarginMode), int(GapMarginMode::Percent));
    QCOMPARE(parsed.settings.bandDrift, 4);
    QCOMPARE(parsed.settings.gapMarginPixels, 7);
    QCOMPARE(parsed.settings.gapMarginPercent, 2.5);
    QCOMPARE(parsed.settings.pageAspect, 1.9);
    QCOMPARE(parsed.settings.minPanelAspect, 0.45);
    QCOMPARE(parsed.settings.widthTolerance, 0.01);
    QCOMPARE(parsed.settings.dialogueOvershoot, 0.3);

    // The same allowance reaches the slicer, so a stored table cut with another
    // one is refused rather than shown (I27).
    QCOMPARE(sliceSettingsOf(parsed.settings).dialogueOvershoot, 0.3);

    // The settings are written as numbers and words, not as the interface
    // language of the day.
    const QByteArray json = toJson(document);
    QVERIFY(json.contains("\"gapMode\": \"keep\""));
    QVERIFY(json.contains("\"gapMarginMode\": \"percent\""));
    QVERIFY(json.contains("\"dialogueOvershoot\": 0.3"));
}

QTEST_APPLESS_MAIN(WebtoonSidecarTest)

#include "main.moc"

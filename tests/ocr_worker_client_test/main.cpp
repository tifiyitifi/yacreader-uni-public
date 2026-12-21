#include "ocr_paths.h"
#include "ocr_worker_client.h"

#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QSignalSpy>
#include <QTest>

using namespace Ocr;

class OcrWorkerClientTest : public QObject
{
    Q_OBJECT

private slots:
    void blankImageRoundTripsThroughTheWorker();
    void theWorkerReportsEachTile();
    void aRequestMadeWhileTheWorkerStartsIsAnswered();
    void aSecondRequestWaitsForTheFirstAnswer();
    void cancellingAQueuedRequestDropsIt();
    void aTimedOutRequestIsReportedOnce();
};

void OcrWorkerClientTest::blankImageRoundTripsThroughTheWorker()
{
    const QString appDir = QCoreApplication::applicationDirPath();
#ifdef Q_OS_WIN
    const QString worker = appDir + QStringLiteral("/yacreader-ocr.exe");
#else
    const QString worker = appDir + QStringLiteral("/yacreader-ocr");
#endif
    const EnginePaths paths = defaultEnginePaths(appDir);
    if (!QFileInfo::exists(worker) || !QFileInfo::exists(paths.dll) || !QFileInfo::exists(paths.det) || !QFileInfo::exists(paths.rec)) {
        QSKIP("the OCR worker or its models were not built next to the test");
    }

    WorkerClient client;
    QString error;
    QVERIFY2(client.start(paths, &error), qPrintable(error));
    QTRY_VERIFY_WITH_TIMEOUT(client.isReady(), 30000);

    QSignalSpy results(&client, &WorkerClient::resultReady);
    QSignalSpy failures(&client, &WorkerClient::requestFailed);
    QVERIFY(results.isValid());
    QVERIFY(failures.isValid());

    QImage blank(64, 64, QImage::Format_RGB32);
    blank.fill(Qt::white);
    const int id = client.request(blank);
    QVERIFY(id > 0);

    QTRY_VERIFY_WITH_TIMEOUT(results.count() + failures.count() == 1, 60000);
    QCOMPARE(failures.count(), 0);
    QCOMPARE(results.count(), 1);

    const QList<QVariant> arguments = results.takeFirst();
    QCOMPARE(arguments.at(0).toInt(), id);
    const Result result = arguments.at(1).value<Result>();
    QCOMPARE(result.tiles, 1);
    QVERIFY(result.elapsedMs >= 0);
    QVERIFY(result.blocks.isEmpty());
    QVERIFY(!result.model.isEmpty());

    client.stop();
    QVERIFY(!client.isReady());
}

void OcrWorkerClientTest::theWorkerReportsEachTile()
{
    // Given a blank image taller than one tile,
    // When it is recognized,
    // Then the worker reports every tile and the last report is the last tile.
    const QString appDir = QCoreApplication::applicationDirPath();
#ifdef Q_OS_WIN
    const QString worker = appDir + QStringLiteral("/yacreader-ocr.exe");
#else
    const QString worker = appDir + QStringLiteral("/yacreader-ocr");
#endif
    const EnginePaths paths = defaultEnginePaths(appDir);
    if (!QFileInfo::exists(worker) || !QFileInfo::exists(paths.dll) || !QFileInfo::exists(paths.det) || !QFileInfo::exists(paths.rec)) {
        QSKIP("the OCR worker or its models were not built next to the test");
    }

    WorkerClient client;
    QString error;
    QVERIFY2(client.start(paths, &error), qPrintable(error));
    QTRY_VERIFY_WITH_TIMEOUT(client.isReady(), 30000);

    QSignalSpy results(&client, &WorkerClient::resultReady);
    QSignalSpy failures(&client, &WorkerClient::requestFailed);
    QSignalSpy progress(&client, &WorkerClient::progress);
    QVERIFY(results.isValid());
    QVERIFY(failures.isValid());
    QVERIFY(progress.isValid());

    QImage tall(64, 4500, QImage::Format_RGB32);
    tall.fill(Qt::white);
    const int id = client.request(tall);
    QVERIFY(id > 0);

    QTRY_VERIFY_WITH_TIMEOUT(results.count() + failures.count() == 1, 120000);
    QCOMPARE(failures.count(), 0);
    QCOMPARE(results.count(), 1);

    const Result result = results.takeFirst().at(1).value<Result>();
    QVERIFY(result.tiles > 1);
    QVERIFY(progress.count() >= result.tiles);

    const QList<QVariant> last = progress.takeLast();
    QCOMPARE(last.at(0).toInt(), id);
    QCOMPARE(last.at(1).toInt(), result.tiles);
    QCOMPARE(last.at(2).toInt(), result.tiles);

    client.stop();
}

void OcrWorkerClientTest::aRequestMadeWhileTheWorkerStartsIsAnswered()
{
    // Given a worker that has just been asked to start,
    // When a request is made before the handshake arrives,
    // Then the request is queued and answered once the worker is ready.
    const QString appDir = QCoreApplication::applicationDirPath();
#ifdef Q_OS_WIN
    const QString worker = appDir + QStringLiteral("/yacreader-ocr.exe");
#else
    const QString worker = appDir + QStringLiteral("/yacreader-ocr");
#endif
    const EnginePaths paths = defaultEnginePaths(appDir);
    if (!QFileInfo::exists(worker) || !QFileInfo::exists(paths.dll) || !QFileInfo::exists(paths.det) || !QFileInfo::exists(paths.rec)) {
        QSKIP("the OCR worker or its models were not built next to the test");
    }

    WorkerClient client;
    QString error;
    QVERIFY2(client.start(paths, &error), qPrintable(error));

    QSignalSpy results(&client, &WorkerClient::resultReady);
    QSignalSpy failures(&client, &WorkerClient::requestFailed);
    QSignalSpy ready(&client, &WorkerClient::readyChanged);

    QImage blank(64, 64, QImage::Format_RGB32);
    blank.fill(Qt::white);
    const int id = client.request(blank);
    QVERIFY(id > 0);

    QTRY_VERIFY_WITH_TIMEOUT(results.count() + failures.count() == 1, 60000);
    QCOMPARE(failures.count(), 0);
    QCOMPARE(results.count(), 1);
    QCOMPARE(results.takeFirst().at(0).toInt(), id);
    QVERIFY(!ready.isEmpty());

    client.stop();
}

void OcrWorkerClientTest::aSecondRequestWaitsForTheFirstAnswer()
{
    // Given a worker busy with a tall image,
    // When a second request is made before the first answer arrives,
    // Then both answers arrive, in the order the requests were made.
    const QString appDir = QCoreApplication::applicationDirPath();
#ifdef Q_OS_WIN
    const QString worker = appDir + QStringLiteral("/yacreader-ocr.exe");
#else
    const QString worker = appDir + QStringLiteral("/yacreader-ocr");
#endif
    const EnginePaths paths = defaultEnginePaths(appDir);
    if (!QFileInfo::exists(worker) || !QFileInfo::exists(paths.dll) || !QFileInfo::exists(paths.det) || !QFileInfo::exists(paths.rec)) {
        QSKIP("the OCR worker or its models were not built next to the test");
    }

    WorkerClient client;
    QString error;
    QVERIFY2(client.start(paths, &error), qPrintable(error));
    QTRY_VERIFY_WITH_TIMEOUT(client.isReady(), 30000);

    QSignalSpy results(&client, &WorkerClient::resultReady);
    QSignalSpy failures(&client, &WorkerClient::requestFailed);
    QVERIFY(results.isValid());
    QVERIFY(failures.isValid());

    QImage tall(64, 4500, QImage::Format_RGB32);
    tall.fill(Qt::white);
    QImage blank(64, 64, QImage::Format_RGB32);
    blank.fill(Qt::white);

    const int first = client.request(tall);
    const int second = client.request(blank);
    QVERIFY(first > 0);
    QVERIFY(second > 0);

    QTRY_VERIFY_WITH_TIMEOUT(results.count() >= 1, 120000);
    QTRY_VERIFY_WITH_TIMEOUT(results.count() == 2, 30000);
    QCOMPARE(failures.count(), 0);
    QCOMPARE(results.at(0).at(0).toInt(), first);
    QCOMPARE(results.at(1).at(0).toInt(), second);

    client.stop();
}

void OcrWorkerClientTest::cancellingAQueuedRequestDropsIt()
{
    // Given a request in flight and a second one waiting behind it,
    // When the wait is cancelled and a third request is made,
    // Then only the third request is answered: neither the cancelled in-flight
    // answer nor the dropped queued one reaches the caller.
    const QString appDir = QCoreApplication::applicationDirPath();
#ifdef Q_OS_WIN
    const QString worker = appDir + QStringLiteral("/yacreader-ocr.exe");
#else
    const QString worker = appDir + QStringLiteral("/yacreader-ocr");
#endif
    const EnginePaths paths = defaultEnginePaths(appDir);
    if (!QFileInfo::exists(worker) || !QFileInfo::exists(paths.dll) || !QFileInfo::exists(paths.det) || !QFileInfo::exists(paths.rec)) {
        QSKIP("the OCR worker or its models were not built next to the test");
    }

    WorkerClient client;
    QString error;
    QVERIFY2(client.start(paths, &error), qPrintable(error));
    QTRY_VERIFY_WITH_TIMEOUT(client.isReady(), 30000);

    QSignalSpy results(&client, &WorkerClient::resultReady);
    QSignalSpy failures(&client, &WorkerClient::requestFailed);
    QVERIFY(results.isValid());
    QVERIFY(failures.isValid());

    QImage tall(64, 4500, QImage::Format_RGB32);
    tall.fill(Qt::white);
    QImage blank(64, 64, QImage::Format_RGB32);
    blank.fill(Qt::white);

    const int first = client.request(tall);
    const int queued = client.request(blank);
    client.cancelPending();
    const int third = client.request(blank);
    QVERIFY(first > 0);
    QVERIFY(queued > 0);
    QVERIFY(third > 0);

    QTRY_VERIFY_WITH_TIMEOUT(results.count() + failures.count() >= 1, 120000);

    QCOMPARE(results.count(), 1);
    QCOMPARE(failures.count(), 0);
    QCOMPARE(results.at(0).at(0).toInt(), third);

    client.stop();
}

void OcrWorkerClientTest::aTimedOutRequestIsReportedOnce()
{
    // Given a worker busy with an image and a deadline far shorter than its work,
    // When the deadline passes,
    // Then the request fails once and no second error is raised for it.
    const QString appDir = QCoreApplication::applicationDirPath();
#ifdef Q_OS_WIN
    const QString worker = appDir + QStringLiteral("/yacreader-ocr.exe");
#else
    const QString worker = appDir + QStringLiteral("/yacreader-ocr");
#endif
    const EnginePaths paths = defaultEnginePaths(appDir);
    if (!QFileInfo::exists(worker) || !QFileInfo::exists(paths.dll) || !QFileInfo::exists(paths.det) || !QFileInfo::exists(paths.rec)) {
        QSKIP("the OCR worker or its models were not built next to the test");
    }

    WorkerClient client(nullptr, 10);
    QString error;
    QVERIFY2(client.start(paths, &error), qPrintable(error));
    QTRY_VERIFY_WITH_TIMEOUT(client.isReady(), 30000);

    QSignalSpy failures(&client, &WorkerClient::requestFailed);
    QSignalSpy errors(&client, &WorkerClient::errorOccurred);
    QVERIFY(failures.isValid());
    QVERIFY(errors.isValid());

    QImage tall(64, 4500, QImage::Format_RGB32);
    tall.fill(Qt::white);
    const int id = client.request(tall);
    QVERIFY(id > 0);

    QTRY_VERIFY_WITH_TIMEOUT(failures.count() >= 1, 30000);
    QTest::qWait(200);
    QCOMPARE(failures.count(), 1);
    QCOMPARE(failures.at(0).at(0).toInt(), id);
    QCOMPARE(errors.count(), 0);

    client.stop();
}

QTEST_GUILESS_MAIN(OcrWorkerClientTest)

#include "main.moc"

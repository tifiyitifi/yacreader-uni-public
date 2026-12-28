// Shared update check: release tag decisions, response interpretation, shared
// preferences and the network checker against a loopback HTTP server.

#include "update_checker.h"
#include "yacreader_global.h"

#include <QHostAddress>
#include <QNetworkProxy>
#include <QSettings>
#include <QSignalSpy>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTemporaryDir>
#include <QTest>
#include <QTimer>
#include <QUrl>
#include <QVersionNumber>

#include <memory>

using namespace YACReader::AppUpdate;

namespace {

void attachServer(QTcpServer &server, const QByteArray &response)
{
    QObject::connect(&server, &QTcpServer::newConnection, &server, [&server, response] {
        while (QTcpSocket *socket = server.nextPendingConnection()) {
            QObject::connect(socket, &QTcpSocket::disconnected, socket, &QObject::deleteLater);
            auto answered = std::make_shared<bool>(false);
            QObject::connect(socket, &QTcpSocket::readyRead, socket, [socket, response, answered] {
                if (*answered)
                    return;
                *answered = true;
                socket->readAll();
                socket->write(response);
                socket->disconnectFromHost();
            });
        }
    });
}

quint16 startServer(QTcpServer &server, const QByteArray &response)
{
    if (!server.listen(QHostAddress::LocalHost, 0))
        return 0;
    attachServer(server, response);
    return server.serverPort();
}

ReleaseSource loopbackSource(quint16 port)
{
    const QString base = QStringLiteral("http://127.0.0.1:%1/owner/repo/").arg(port);
    return ReleaseSource { QUrl(base + QStringLiteral("releases/latest")), base + QStringLiteral("releases/tag/") };
}

QByteArray redirectTo(quint16 port, const QString &path)
{
    return QByteArrayLiteral("HTTP/1.1 302 Found\r\nLocation: http://127.0.0.1:") + QByteArray::number(port) + path.toUtf8() +
            QByteArrayLiteral("\r\nContent-Length: 0\r\nConnection: close\r\n\r\n");
}

} // namespace

class UpdateCheckerTest : public QObject
{
    Q_OBJECT
private slots:
    void init();
    void cleanup();

    void aNewerReleaseIsOffered();
    void theSameVersionIsUpToDate();
    void anOlderReleaseIsNotOffered();
    void aMalformedTagIsNotTakenForUpToDate();
    void aMalformedRunningVersionIsNotCompared();
    void theTagPrefixIsDropped();
    void aTagIsReadFromTheReleaseRedirect();
    void aRedirectWithoutATagIsNotUpToDate();
    void aPageThatIsNotARedirectIsNotUpToDate();
    void aMissingReleaseMeansNothingWasPublished();
    void aRateLimitAnswerIsAFailure();
    void aRenameRedirectIsAskedAgain();
    void aCrossHostRedirectIsNotFollowed();
    void aCrossHostTagRedirectIsNotAccepted();
    void aCrossPortTagRedirectIsNotAccepted();
    void theCheckerReportsANewerReleaseFromTheRedirect();
    void theCheckerReportsUpToDateWhenTheReleaseRedirectNamesTheCurrentVersion();
    void theCheckerReportsAFailureForAnUnreadableAnswer();
    void theTimeoutCoversAllRedirectHops();
    void aStartupCheckRunsOnlyOnceADay();
    void theStartupCheckCanBeTurnedOff();
    void aTestBuildNeverStartsAnAutomaticCheck();
    void aSkippedVersionIsNotOfferedAgain();
    void theUpdatePreferencesKeepTheirOtherKeys();

private:
    QNetworkProxy oldProxy;
};

void UpdateCheckerTest::init()
{
    oldProxy = QNetworkProxy::applicationProxy();
    QNetworkProxy::setApplicationProxy(QNetworkProxy(QNetworkProxy::NoProxy));
}

void UpdateCheckerTest::cleanup()
{
    QNetworkProxy::setApplicationProxy(oldProxy);
}

void UpdateCheckerTest::aNewerReleaseIsOffered()
{
    const auto verdict = classifyReleaseTag(QStringLiteral("10.7.1"), QStringLiteral("v10.7.2"));
    QCOMPARE(static_cast<int>(verdict.kind), static_cast<int>(VersionVerdict::Kind::NewerAvailable));
    QCOMPARE(verdict.latestVersion, QStringLiteral("10.7.2"));
}

void UpdateCheckerTest::theSameVersionIsUpToDate()
{
    const auto verdict = classifyReleaseTag(QStringLiteral("10.7.1"), QStringLiteral("v10.7.1"));
    QCOMPARE(static_cast<int>(verdict.kind), static_cast<int>(VersionVerdict::Kind::UpToDate));
    QCOMPARE(verdict.latestVersion, QStringLiteral("10.7.1"));
}

void UpdateCheckerTest::anOlderReleaseIsNotOffered()
{
    const auto verdict = classifyReleaseTag(QStringLiteral("10.7.2"), QStringLiteral("v10.7.1"));
    QCOMPARE(static_cast<int>(verdict.kind), static_cast<int>(VersionVerdict::Kind::UpToDate));
    QCOMPARE(verdict.latestVersion, QStringLiteral("10.7.1"));
}

void UpdateCheckerTest::aMalformedTagIsNotTakenForUpToDate()
{
    for (const auto &tag : { QStringLiteral("v2.0.0.local"), QStringLiteral("v10.7"), QStringLiteral("latest") }) {
        const auto verdict = classifyReleaseTag(QStringLiteral("10.7.1"), tag);
        QCOMPARE(static_cast<int>(verdict.kind), static_cast<int>(VersionVerdict::Kind::Malformed));
    }
}

void UpdateCheckerTest::aMalformedRunningVersionIsNotCompared()
{
    const auto verdict = classifyReleaseTag(QStringLiteral("10.7.1-upstream-10.6.0"), QStringLiteral("v10.7.2"));
    QCOMPARE(static_cast<int>(verdict.kind), static_cast<int>(VersionVerdict::Kind::Malformed));
}

void UpdateCheckerTest::theTagPrefixIsDropped()
{
    QCOMPARE(stripTagPrefix(QStringLiteral("v10.7.1")), QStringLiteral("10.7.1"));
    QCOMPARE(stripTagPrefix(QStringLiteral("V10.7.1")), QStringLiteral("10.7.1"));
    QCOMPARE(stripTagPrefix(QStringLiteral("10.7.1")), QStringLiteral("10.7.1"));
}

void UpdateCheckerTest::aTagIsReadFromTheReleaseRedirect()
{
    const QUrl asked(QStringLiteral("https://github.com/owner/repo/releases/latest"));
    const auto response = interpretLatestResponse(
            302, QStringLiteral("https://github.com/owner/repo/releases/tag/v10.7.2"), asked);
    QCOMPARE(static_cast<int>(response.kind), static_cast<int>(LatestResponse::Kind::Tag));
    QCOMPARE(response.tag, QStringLiteral("v10.7.2"));
}

void UpdateCheckerTest::aRedirectWithoutATagIsNotUpToDate()
{
    const QUrl asked(QStringLiteral("https://github.com/owner/repo/releases/latest"));
    const auto response = interpretLatestResponse(302, QStringLiteral("https://github.com/owner/repo/releases"), asked);
    QCOMPARE(static_cast<int>(response.kind), static_cast<int>(LatestResponse::Kind::Failure));
}

void UpdateCheckerTest::aPageThatIsNotARedirectIsNotUpToDate()
{
    const QUrl asked(QStringLiteral("https://github.com/owner/repo/releases/latest"));
    const auto page = interpretLatestResponse(200, QString(), asked);
    QCOMPARE(static_cast<int>(page.kind), static_cast<int>(LatestResponse::Kind::Failure));

    const auto signIn = interpretLatestResponse(
            302, QStringLiteral("https://github.com/login?return_to=owner%2Frepo"), asked);
    QCOMPARE(static_cast<int>(signIn.kind), static_cast<int>(LatestResponse::Kind::Failure));
}

void UpdateCheckerTest::aMissingReleaseMeansNothingWasPublished()
{
    const QUrl asked(QStringLiteral("https://github.com/owner/repo/releases/latest"));
    const auto response = interpretLatestResponse(404, QString(), asked);
    QCOMPARE(static_cast<int>(response.kind), static_cast<int>(LatestResponse::Kind::NoRelease));
}

void UpdateCheckerTest::aRateLimitAnswerIsAFailure()
{
    const QUrl asked(QStringLiteral("https://github.com/owner/repo/releases/latest"));
    const auto response = interpretLatestResponse(429, QString(), asked);
    QCOMPARE(static_cast<int>(response.kind), static_cast<int>(LatestResponse::Kind::Failure));
    QVERIFY(response.detail.contains(QStringLiteral("429")));
}

void UpdateCheckerTest::aRenameRedirectIsAskedAgain()
{
    const QUrl asked(QStringLiteral("https://github.com/owner/repo/releases/latest"));
    const QUrl moved(QStringLiteral("https://github.com/new-owner/repo/releases/latest"));
    const auto response = interpretLatestResponse(301, moved.toString(), asked);
    QCOMPARE(static_cast<int>(response.kind), static_cast<int>(LatestResponse::Kind::Redirect));
    QCOMPARE(response.redirectTarget, moved);
}

void UpdateCheckerTest::aCrossHostRedirectIsNotFollowed()
{
    const QUrl asked(QStringLiteral("https://github.com/owner/repo/releases/latest"));
    const auto response = interpretLatestResponse(
            302, QStringLiteral("https://evil.example/owner/repo/releases/latest"), asked);
    QCOMPARE(static_cast<int>(response.kind), static_cast<int>(LatestResponse::Kind::Failure));
}

void UpdateCheckerTest::aCrossHostTagRedirectIsNotAccepted()
{
    const QUrl asked(QStringLiteral("https://github.com/owner/repo/releases/latest"));
    for (const auto &location : { QStringLiteral("https://evil.example/owner/repo/releases/tag/v10.7.2"),
                                  QStringLiteral("http://github.com/owner/repo/releases/tag/v10.7.2") }) {
        const auto response = interpretLatestResponse(302, location, asked);
        QCOMPARE(static_cast<int>(response.kind), static_cast<int>(LatestResponse::Kind::Failure));
        QVERIFY(response.tag.isEmpty());
    }
}

void UpdateCheckerTest::aCrossPortTagRedirectIsNotAccepted()
{
    const QUrl asked(QStringLiteral("https://github.com/owner/repo/releases/latest"));
    const auto sameDefaultPort = interpretLatestResponse(
            302, QStringLiteral("https://github.com:443/owner/repo/releases/tag/v10.7.2"), asked);
    QCOMPARE(static_cast<int>(sameDefaultPort.kind), static_cast<int>(LatestResponse::Kind::Tag));
    QCOMPARE(sameDefaultPort.tag, QStringLiteral("v10.7.2"));

    const auto otherPort = interpretLatestResponse(
            302, QStringLiteral("https://github.com:8443/owner/repo/releases/tag/v10.7.2"), asked);
    QCOMPARE(static_cast<int>(otherPort.kind), static_cast<int>(LatestResponse::Kind::Failure));
    QVERIFY(otherPort.tag.isEmpty());

    const QUrl loopbackAsked(QStringLiteral("http://127.0.0.1:8080/owner/repo/releases/latest"));
    const auto loopbackOtherPort = interpretLatestResponse(
            302, QStringLiteral("http://127.0.0.1:9090/owner/repo/releases/tag/v10.7.2"), loopbackAsked);
    QCOMPARE(static_cast<int>(loopbackOtherPort.kind), static_cast<int>(LatestResponse::Kind::Failure));
    QVERIFY(loopbackOtherPort.tag.isEmpty());
}

void UpdateCheckerTest::theCheckerReportsANewerReleaseFromTheRedirect()
{
    const QString newerVersion = QStringLiteral("%1.0.0").arg(
            QVersionNumber::fromString(QString::fromLatin1(VERSION)).majorVersion() + 1);
    QTcpServer server;
    QVERIFY(server.listen(QHostAddress::LocalHost, 0));
    const auto port = server.serverPort();
    const auto response = redirectTo(port, QStringLiteral("/owner/repo/releases/tag/v") + newerVersion);
    attachServer(server, response);

    const auto source = loopbackSource(port);
    UpdateChecker checker(nullptr, source, 5000);
    QSignalSpy available(&checker, &UpdateChecker::updateAvailable);
    QSignalSpy upToDate(&checker, &UpdateChecker::upToDate);
    QVERIFY(available.isValid());
    checker.check();
    QVERIFY(available.wait(5000));
    QCOMPARE(available.count(), 1);
    QCOMPARE(available.at(0).at(0).toString(), newerVersion);
    QCOMPARE(available.at(0).at(1).toUrl(), QUrl(source.releasePagePrefix + QStringLiteral("v") + newerVersion));
    QCOMPARE(upToDate.count(), 0);
}

void UpdateCheckerTest::theCheckerReportsUpToDateWhenTheReleaseRedirectNamesTheCurrentVersion()
{
    QTcpServer server;
    QVERIFY(server.listen(QHostAddress::LocalHost, 0));
    const auto port = server.serverPort();
    const auto response = redirectTo(port, QStringLiteral("/owner/repo/releases/tag/v") + QString::fromLatin1(VERSION));
    attachServer(server, response);

    UpdateChecker checker(nullptr, loopbackSource(port), 5000);
    QSignalSpy available(&checker, &UpdateChecker::updateAvailable);
    QSignalSpy upToDate(&checker, &UpdateChecker::upToDate);
    QVERIFY(upToDate.isValid());
    checker.check();
    QVERIFY(upToDate.wait(5000));
    QCOMPARE(upToDate.count(), 1);
    QCOMPARE(available.count(), 0);
}

void UpdateCheckerTest::theCheckerReportsAFailureForAnUnreadableAnswer()
{
    QTcpServer server;
    const auto port = startServer(server, QByteArrayLiteral("HTTP/1.1 200 OK\r\nContent-Length: 5\r\nConnection: close\r\n\r\nhello"));
    QVERIFY(port != 0);

    UpdateChecker checker(nullptr, loopbackSource(port), 5000);
    QSignalSpy failed(&checker, &UpdateChecker::failed);
    QSignalSpy upToDate(&checker, &UpdateChecker::upToDate);
    QVERIFY(failed.isValid());
    checker.check();
    QVERIFY(failed.wait(5000));
    QCOMPARE(failed.count(), 1);
    QCOMPARE(upToDate.count(), 0);
}

void UpdateCheckerTest::theTimeoutCoversAllRedirectHops()
{
    QTcpServer server;
    QVERIFY(server.listen(QHostAddress::LocalHost, 0));
    const auto port = server.serverPort();
    const QByteArray response = redirectTo(port, QStringLiteral("/owner/repo/releases/latest"));
    constexpr int hopDelayMs = 400;
    QObject::connect(&server, &QTcpServer::newConnection, &server, [&server, response] {
        while (QTcpSocket *socket = server.nextPendingConnection()) {
            QObject::connect(socket, &QTcpSocket::disconnected, socket, &QObject::deleteLater);
            auto answered = std::make_shared<bool>(false);
            QObject::connect(socket, &QTcpSocket::readyRead, socket, [socket, response, answered] {
                if (*answered)
                    return;
                *answered = true;
                socket->readAll();
                QTimer::singleShot(hopDelayMs, socket, [socket, response] {
                    socket->write(response);
                    socket->disconnectFromHost();
                });
            });
        }
    });

    // Every hop answers well inside the timeout, but four hops take longer than
    // it: the timeout has to cover the whole check, not restart for each hop.
    UpdateChecker checker(nullptr, loopbackSource(port), 1000);
    QSignalSpy failed(&checker, &UpdateChecker::failed);
    QVERIFY(failed.isValid());
    checker.check();
    QVERIFY(failed.wait(3000));
    QCOMPARE(failed.count(), 1);
    QCOMPARE(failed.at(0).at(0).toString(), QStringLiteral("timeout"));
}

void UpdateCheckerTest::aStartupCheckRunsOnlyOnceADay()
{
    UpdatePreferences preferences;
    QVERIFY(shouldRunStartupCheck(preferences, QDate(2026, 12, 24), false));

    preferences.lastCheck = QDate(2026, 12, 24);
    QVERIFY(!shouldRunStartupCheck(preferences, QDate(2026, 12, 24), false));
    QVERIFY(shouldRunStartupCheck(preferences, QDate(2026, 12, 25), false));
}

void UpdateCheckerTest::theStartupCheckCanBeTurnedOff()
{
    UpdatePreferences preferences;
    preferences.autoCheck = false;
    QVERIFY(!shouldRunStartupCheck(preferences, QDate(2026, 12, 24), false));

    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const auto path = dir.filePath(QStringLiteral("YACReaderCommon.ini"));
    preferences.lastCheck = QDate(2026, 12, 23);
    saveUpdatePreferences(preferences, path);
    const auto loaded = readUpdatePreferences(path);
    QVERIFY(!loaded.autoCheck);
    QCOMPARE(loaded.lastCheck, QDate(2026, 12, 23));
}

void UpdateCheckerTest::aTestBuildNeverStartsAnAutomaticCheck()
{
    UpdatePreferences preferences;
    QVERIFY(!shouldRunStartupCheck(preferences, QDate(2026, 12, 24), true));
    QVERIFY(shouldRunStartupCheck(preferences, QDate(2026, 12, 24), false));
}

void UpdateCheckerTest::aSkippedVersionIsNotOfferedAgain()
{
    UpdatePreferences preferences;
    QVERIFY(shouldOfferUpdate(preferences, QStringLiteral("10.7.2")));

    preferences.skippedVersion = QStringLiteral("10.7.2");
    QVERIFY(!shouldOfferUpdate(preferences, QStringLiteral("10.7.2")));
    QVERIFY(shouldOfferUpdate(preferences, QStringLiteral("10.7.3")));
}

void UpdateCheckerTest::theUpdatePreferencesKeepTheirOtherKeys()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const auto path = dir.filePath(QStringLiteral("YACReaderCommon.ini"));

    const auto defaults = readUpdatePreferences(path);
    QVERIFY(defaults.autoCheck);
    QVERIFY(defaults.lastCheck.isNull());
    QVERIFY(defaults.skippedVersion.isEmpty());

    UpdatePreferences saved;
    saved.autoCheck = false;
    saved.lastCheck = QDate(2026, 12, 24);
    saved.skippedVersion = QStringLiteral("10.7.2");
    saveUpdatePreferences(saved, path);

    auto changed = readUpdatePreferences(path);
    QCOMPARE(changed.autoCheck, false);
    QCOMPARE(changed.lastCheck, QDate(2026, 12, 24));
    QCOMPARE(changed.skippedVersion, QStringLiteral("10.7.2"));

    changed.autoCheck = true;
    saveUpdatePreferences(changed, path);

    const auto after = readUpdatePreferences(path);
    QCOMPARE(after.autoCheck, true);
    QCOMPARE(after.lastCheck, QDate(2026, 12, 24));
    QCOMPARE(after.skippedVersion, QStringLiteral("10.7.2"));

    QSettings raw(path, QSettings::IniFormat);
    QVERIFY(raw.contains(QStringLiteral("AUTO_CHECK_UPDATES")));
    QVERIFY(raw.contains(QStringLiteral("LAST_UPDATE_CHECK")));
    QVERIFY(raw.contains(QStringLiteral("SKIPPED_UPDATE_VERSION")));
}

QTEST_GUILESS_MAIN(UpdateCheckerTest)
#include "main.moc"

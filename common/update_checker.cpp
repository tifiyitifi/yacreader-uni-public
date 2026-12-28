#include "update_checker.h"

#include "yacreader_global.h"

#include <QDir>
#include <QFileInfo>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QRegularExpression>
#include <QSettings>
#include <QTimer>
#include <QVersionNumber>

namespace YACReader {
namespace AppUpdate {

namespace {

constexpr auto autoCheckKey = "AUTO_CHECK_UPDATES";
constexpr auto lastCheckKey = "LAST_UPDATE_CHECK";
constexpr auto skippedVersionKey = "SKIPPED_UPDATE_VERSION";

QString settingsPathOrCommon(const QString &settingsPath)
{
    return settingsPath.isEmpty() ? YACReader::getCommonSettingsFilePath() : settingsPath;
}

bool isStrictReleaseVersion(const QString &version)
{
    static const QRegularExpression pattern(QStringLiteral("^\\d+\\.\\d+\\.\\d+$"));
    return pattern.match(version).hasMatch();
}

QString tagFromLocation(const QUrl &target)
{
    const auto segments = target.path().split(QLatin1Char('/'), Qt::SkipEmptyParts);
    for (qsizetype i = 0; i + 2 < segments.size(); ++i) {
        if (segments.at(i) == QStringLiteral("releases") && segments.at(i + 1) == QStringLiteral("tag"))
            return segments.at(i + 2);
    }
    return { };
}

int effectivePort(const QUrl &url)
{
    if (url.port() != -1)
        return url.port();
    const QString scheme = url.scheme().toLower();
    if (scheme == QStringLiteral("http"))
        return 80;
    if (scheme == QStringLiteral("https"))
        return 443;
    return -1;
}

bool hasSameOrigin(const QUrl &target, const QUrl &asked)
{
    if (!target.isValid() || target.scheme().isEmpty() || target.host().isEmpty())
        return false;
    if (target.host().compare(asked.host(), Qt::CaseInsensitive) != 0)
        return false;
    if (target.scheme().compare(asked.scheme(), Qt::CaseInsensitive) != 0)
        return false;
    return effectivePort(target) == effectivePort(asked);
}

bool isLatestProbe(const QUrl &target, const QUrl &asked)
{
    if (!hasSameOrigin(target, asked))
        return false;
    const auto segments = target.path().split(QLatin1Char('/'), Qt::SkipEmptyParts);
    return segments.size() >= 2 && segments.at(segments.size() - 2) == QStringLiteral("releases") &&
            segments.last() == QStringLiteral("latest");
}

} // namespace

ReleaseSource ReleaseSource::published()
{
    const QString base = QStringLiteral("https://github.com/tifiyitifi/yacreader-uni-public/releases/");
    return { QUrl(base + QStringLiteral("latest")), base + QStringLiteral("tag/") };
}

QString stripTagPrefix(const QString &tag)
{
    QString text = tag.trimmed();
    if (text.startsWith(QLatin1Char('v')) || text.startsWith(QLatin1Char('V')))
        text.remove(0, 1);
    return text;
}

LatestResponse interpretLatestResponse(int status, const QString &locationHeader, const QUrl &askedUrl)
{
    LatestResponse response;

    if (status == 404) {
        response.kind = LatestResponse::Kind::NoRelease;
        response.detail = QStringLiteral("404");
        return response;
    }

    const bool isRedirect = status >= 300 && status < 400;
    if (isRedirect) {
        const QString location = locationHeader.trimmed();
        if (location.isEmpty()) {
            response.detail = QStringLiteral("redirect without a location");
            return response;
        }
        const QUrl target = askedUrl.resolved(QUrl(location));
        const QString tag = tagFromLocation(target);
        if (!tag.isEmpty() && hasSameOrigin(target, askedUrl)) {
            response.kind = LatestResponse::Kind::Tag;
            response.tag = tag;
            response.redirectTarget = target;
            return response;
        }
        if (isLatestProbe(target, askedUrl)) {
            response.kind = LatestResponse::Kind::Redirect;
            response.redirectTarget = target;
            return response;
        }
        response.detail = QStringLiteral("unreadable release redirect (%1)").arg(location);
        return response;
    }

    if (status == 200) {
        response.detail = QStringLiteral("status 200");
        return response;
    }

    response.detail = QStringLiteral("status %1").arg(status);
    return response;
}

VersionVerdict classifyReleaseTag(const QString &currentVersion, const QString &rawTag)
{
    VersionVerdict verdict;
    verdict.latestVersion = stripTagPrefix(rawTag);

    if (!isStrictReleaseVersion(currentVersion) || !isStrictReleaseVersion(verdict.latestVersion))
        return verdict;

    const auto current = QVersionNumber::fromString(currentVersion);
    const auto latest = QVersionNumber::fromString(verdict.latestVersion);
    verdict.kind = QVersionNumber::compare(latest, current) > 0
            ? VersionVerdict::Kind::NewerAvailable
            : VersionVerdict::Kind::UpToDate;
    return verdict;
}

UpdatePreferences readUpdatePreferences(const QString &settingsPath)
{
    QSettings settings(settingsPathOrCommon(settingsPath), QSettings::IniFormat);
    UpdatePreferences preferences;
    preferences.autoCheck = settings.value(QLatin1String(autoCheckKey), true).toBool();
    preferences.lastCheck = settings.value(QLatin1String(lastCheckKey)).toDate();
    preferences.skippedVersion = settings.value(QLatin1String(skippedVersionKey)).toString();
    return preferences;
}

void saveUpdatePreferences(const UpdatePreferences &preferences, const QString &settingsPath)
{
    const QString path = settingsPathOrCommon(settingsPath);
    QDir().mkpath(QFileInfo(path).absolutePath());
    QSettings settings(path, QSettings::IniFormat);
    settings.setValue(QLatin1String(autoCheckKey), preferences.autoCheck);
    settings.setValue(QLatin1String(lastCheckKey), preferences.lastCheck);
    settings.setValue(QLatin1String(skippedVersionKey), preferences.skippedVersion);
    settings.sync();
}

bool shouldRunStartupCheck(const UpdatePreferences &preferences, const QDate &today, bool testMode)
{
    if (testMode || !preferences.autoCheck)
        return false;
    return preferences.lastCheck.isNull() || preferences.lastCheck != today;
}

bool shouldOfferUpdate(const UpdatePreferences &preferences, const QString &latestVersion)
{
    if (latestVersion.isEmpty())
        return false;
    return latestVersion != preferences.skippedVersion;
}

UpdateChecker::UpdateChecker(QObject *parent, ReleaseSource source, int timeoutMs)
    : QObject(parent),
      source(std::move(source)),
      manager(new QNetworkAccessManager(this)),
      timeoutTimer(new QTimer(this)),
      timeoutMs(timeoutMs)
{
    timeoutTimer->setSingleShot(true);
    connect(timeoutTimer, &QTimer::timeout, this, [this] {
        timedOut = true;
        if (reply != nullptr)
            reply->abort();
    });
}

bool UpdateChecker::isRunning() const
{
    return running;
}

void UpdateChecker::check()
{
    if (running)
        return;
    running = true;
    timedOut = false;
    hops = 0;
    asked = source.latestReleaseUrl;
    // One deadline for the whole check: redirect hops share it instead of
    // restarting it, so a slow chain cannot keep a manual check waiting.
    timeoutTimer->start(timeoutMs);
    request(asked);
}

void UpdateChecker::request(const QUrl &url)
{
    QNetworkRequest request(url);
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::ManualRedirectPolicy);
    request.setRawHeader("User-Agent",
                         QByteArrayLiteral("YACReaderUni/") + QByteArray(VERSION) +
                                 QByteArrayLiteral(" (+https://github.com/tifiyitifi/yacreader-uni-public)"));
    request.setRawHeader("Accept", "application/vnd.github+json");

    reply = manager->get(request);
    connect(reply, &QNetworkReply::finished, this, &UpdateChecker::onReplyFinished);
}

void UpdateChecker::finishWithFailure(const QString &detail)
{
    timeoutTimer->stop();
    running = false;
    emit failed(detail);
}

void UpdateChecker::onReplyFinished()
{
    auto *finishedReply = qobject_cast<QNetworkReply *>(sender());
    if (finishedReply == nullptr || finishedReply != reply)
        return;

    reply = nullptr;

    const bool abortedByTimeout = timedOut;
    timedOut = false;
    const int status = finishedReply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    const QString location = QString::fromUtf8(finishedReply->rawHeader("Location"));
    const QString errorString = finishedReply->errorString();
    finishedReply->deleteLater();

    if (abortedByTimeout) {
        finishWithFailure(QStringLiteral("timeout"));
        return;
    }
    if (status == 0) {
        finishWithFailure(errorString);
        return;
    }

    const auto response = interpretLatestResponse(status, location, asked);
    switch (response.kind) {
    case LatestResponse::Kind::NoRelease:
        timeoutTimer->stop();
        running = false;
        emit upToDate();
        return;

    case LatestResponse::Kind::Tag: {
        const auto verdict = classifyReleaseTag(QString::fromLatin1(VERSION), response.tag);
        if (verdict.kind == VersionVerdict::Kind::Malformed) {
            finishWithFailure(QStringLiteral("latest release tag is not a version: %1").arg(response.tag));
            return;
        }
        timeoutTimer->stop();
        running = false;
        if (verdict.kind == VersionVerdict::Kind::NewerAvailable) {
            emit updateAvailable(verdict.latestVersion,
                                 QUrl(source.releasePagePrefix + QLatin1Char('v') + verdict.latestVersion));
        } else {
            emit upToDate();
        }
        return;
    }

    case LatestResponse::Kind::Redirect:
        if (hops >= maxRedirects) {
            finishWithFailure(QStringLiteral("too many release redirects"));
            return;
        }
        ++hops;
        asked = response.redirectTarget;
        request(asked);
        return;

    case LatestResponse::Kind::Failure:
        finishWithFailure(response.detail);
        return;
    }
}

} // namespace AppUpdate
} // namespace YACReader

#ifndef UPDATE_CHECKER_H
#define UPDATE_CHECKER_H

#include <QDate>
#include <QObject>
#include <QString>
#include <QUrl>

class QNetworkAccessManager;
class QNetworkReply;
class QTimer;

namespace YACReader {
namespace AppUpdate {

// Where a release check reads from. Production uses the public fork mirror; the
// fields are replaceable so the checker can be exercised against a loopback server.
struct ReleaseSource {
    QUrl latestReleaseUrl;
    QString releasePagePrefix;

    static ReleaseSource published();
};

// One answer to the latest-release probe, before any version comparison.
struct LatestResponse {
    enum class Kind {
        Tag,
        NoRelease,
        Redirect,
        Failure
    };

    Kind kind = Kind::Failure;
    QString tag;
    QUrl redirectTarget;
    QString detail;
};

// The outcome of comparing a raw release tag with the running version.
struct VersionVerdict {
    enum class Kind {
        NewerAvailable,
        UpToDate,
        Malformed
    };

    Kind kind = Kind::Malformed;
    QString latestVersion;
};

QString stripTagPrefix(const QString &tag);
LatestResponse interpretLatestResponse(int status, const QString &locationHeader, const QUrl &askedUrl);
VersionVerdict classifyReleaseTag(const QString &currentVersion, const QString &rawTag);

// Shared between the reader and the library in YACReaderCommon.ini.
struct UpdatePreferences {
    bool autoCheck = true;
    QDate lastCheck;
    QString skippedVersion;
};

UpdatePreferences readUpdatePreferences(const QString &settingsPath = QString());
void saveUpdatePreferences(const UpdatePreferences &preferences, const QString &settingsPath = QString());
bool shouldRunStartupCheck(const UpdatePreferences &preferences, const QDate &today, bool testMode = false);
bool shouldOfferUpdate(const UpdatePreferences &preferences, const QString &latestVersion);

// Reads the public repository's /releases/latest redirect with manual redirect
// handling and reports one of: a newer release, up to date, or failure.
class UpdateChecker : public QObject
{
    Q_OBJECT
public:
    explicit UpdateChecker(QObject *parent = nullptr, ReleaseSource source = ReleaseSource::published(), int timeoutMs = 10000);
    void check();
    bool isRunning() const;

signals:
    void updateAvailable(const QString &latestVersion, const QUrl &pageUrl);
    void upToDate();
    void failed(const QString &detail);

private:
    void request(const QUrl &url);
    void finishWithFailure(const QString &detail);
    void onReplyFinished();

    ReleaseSource source;
    QNetworkAccessManager *manager;
    QTimer *timeoutTimer;
    QNetworkReply *reply = nullptr;
    QUrl asked;
    int maxRedirects = 3;
    int hops = 0;
    int timeoutMs;
    bool running = false;
    bool timedOut = false;
};

} // namespace AppUpdate
} // namespace YACReader

#endif // UPDATE_CHECKER_H

#include "update_check_ui.h"

#include "QsLog.h"
#include "update_checker.h"
#include "yacreader_global.h"

#include <QApplication>
#include <QCheckBox>
#include <QDesktopServices>
#include <QLabel>
#include <QMessageBox>
#include <QPushButton>
#include <QStandardPaths>
#include <QTimer>
#include <QVBoxLayout>

using namespace YACReader::AppUpdate;

namespace {

QString displayVersion()
{
    return QString::fromLatin1(YACREADER_DISPLAY_VERSION);
}

} // namespace

UpdateCheckController::UpdateCheckController(QWidget *hostWindow)
    : QObject(hostWindow), hostWindow(hostWindow)
{
}

void UpdateCheckController::scheduleStartupCheck(int delayMs)
{
    QTimer::singleShot(delayMs, this, &UpdateCheckController::runStartupCheck);
}

void UpdateCheckController::checkManually(QPushButton *button)
{
    if (checker != nullptr || startupNoticePending)
        return;
    startCheck(false, button);
}

void UpdateCheckController::runStartupCheck()
{
    if (checker != nullptr || startupNoticePending)
        return;

    const QDate today = QDate::currentDate();
    auto preferences = readUpdatePreferences();
    if (!shouldRunStartupCheck(preferences, today, QStandardPaths::isTestModeEnabled()))
        return;

    // Recorded before the request: a failed or slow startup attempt waits for
    // the next calendar day instead of retrying on every launch.
    preferences.lastCheck = today;
    saveUpdatePreferences(preferences);
    startCheck(true, nullptr);
}

void UpdateCheckController::startCheck(bool startup, QPushButton *button)
{
    startupCheck = startup;
    checkButton = button;
    if (checkButton != nullptr) {
        checkButtonText = checkButton->text();
        checkButtonWasEnabled = checkButton->isEnabled();
        checkButton->setEnabled(false);
        checkButton->setText(tr("Checking for updates…"));
    }

    checker = new UpdateChecker(this);
    connect(checker, &UpdateChecker::updateAvailable, this, &UpdateCheckController::onAvailable);
    connect(checker, &UpdateChecker::upToDate, this, &UpdateCheckController::onUpToDate);
    connect(checker, &UpdateChecker::failed, this, &UpdateCheckController::onFailed);
    checker->check();
}

void UpdateCheckController::cleanupCheck()
{
    if (checker != nullptr) {
        disconnect(checker, nullptr, this, nullptr);
        checker->deleteLater();
        checker = nullptr;
    }
    if (checkButton != nullptr) {
        checkButton->setText(checkButtonText);
        checkButton->setEnabled(checkButtonWasEnabled);
        checkButton = nullptr;
    }
}

void UpdateCheckController::onAvailable(const QString &latestVersion, const QUrl &pageUrl)
{
    const bool wasStartup = startupCheck;
    cleanupCheck();

    if (wasStartup && !shouldOfferUpdate(readUpdatePreferences(), latestVersion))
        return;

    if (wasStartup && !canShowStartupNotice()) {
        startupNoticePending = true;
        pendingVersion = latestVersion;
        pendingPageUrl = pageUrl;
        QTimer::singleShot(1500, this, &UpdateCheckController::retryStartupNotice);
        return;
    }

    presentAvailable(latestVersion, pageUrl, wasStartup);
}

void UpdateCheckController::onUpToDate()
{
    const bool wasStartup = startupCheck;
    cleanupCheck();
    if (wasStartup) {
        QLOG_INFO() << "Startup update check: already using the latest version";
        return;
    }

    QMessageBox::information(hostWindow,
                             tr("No updates"),
                             tr("You are using the latest version of YACReader Uni (%1).").arg(displayVersion()));
}

void UpdateCheckController::onFailed(const QString &detail)
{
    const bool wasStartup = startupCheck;
    cleanupCheck();
    if (wasStartup) {
        QLOG_WARN() << "Startup update check failed:" << detail;
        return;
    }

    QMessageBox box(hostWindow);
    box.setIcon(QMessageBox::Warning);
    box.setWindowTitle(tr("Update check failed"));
    box.setText(tr("Could not check for updates."));
    box.setInformativeText(tr("Check the network connection and try again."));
    box.setDetailedText(detail);
    box.exec();
}

bool UpdateCheckController::canShowStartupNotice() const
{
    if (hostWindow == nullptr || !hostWindow->isVisible())
        return false;
    return QApplication::activeModalWidget() == nullptr;
}

void UpdateCheckController::retryStartupNotice()
{
    if (!startupNoticePending)
        return;
    if (!canShowStartupNotice()) {
        QTimer::singleShot(1500, this, &UpdateCheckController::retryStartupNotice);
        return;
    }

    const QString latestVersion = pendingVersion;
    const QUrl pageUrl = pendingPageUrl;
    startupNoticePending = false;
    pendingVersion.clear();
    pendingPageUrl.clear();

    if (!shouldOfferUpdate(readUpdatePreferences(), latestVersion))
        return;
    presentAvailable(latestVersion, pageUrl, true);
}

void UpdateCheckController::presentAvailable(const QString &latestVersion, const QUrl &pageUrl, bool startup)
{
    auto *box = new QMessageBox(hostWindow);
    box->setWindowTitle(tr("Update available"));
    box->setIcon(QMessageBox::Information);
    box->setText(tr("A new version of YACReader Uni is available."));
    box->setInformativeText(
            tr("Version %1 is available. You are using %2.").arg(latestVersion, displayVersion()));
    auto *downloadButton = box->addButton(tr("Open download page"), QMessageBox::AcceptRole);
    auto *laterButton = box->addButton(tr("Later"), QMessageBox::RejectRole);
    box->setDefaultButton(downloadButton);
    box->setEscapeButton(laterButton);

    if (startup) {
        box->setModal(false);
        box->setWindowModality(Qt::NonModal);
        connect(box, &QMessageBox::finished, this, [this, box, latestVersion, downloadButton, pageUrl] {
            const bool open = box->clickedButton() == downloadButton;
            box->deleteLater();
            if (open)
                QDesktopServices::openUrl(pageUrl);
            else
                rememberSkippedVersion(latestVersion);
        });
        box->show();
        return;
    }

    box->exec();
    const bool open = box->clickedButton() == downloadButton;
    box->deleteLater();
    if (open)
        QDesktopServices::openUrl(pageUrl);
    else
        rememberSkippedVersion(latestVersion);
}

void UpdateCheckController::rememberSkippedVersion(const QString &latestVersion)
{
    auto preferences = readUpdatePreferences();
    if (preferences.skippedVersion == latestVersion)
        return;
    preferences.skippedVersion = latestVersion;
    saveUpdatePreferences(preferences);
}

UpdateOptionsGroup::UpdateOptionsGroup(QWidget *hostWindow, QWidget *parent)
    : QGroupBox(tr("Updates"), parent)
{
    autoCheckBox = new QCheckBox(tr("Check for updates at startup"), this);
    autoCheckBox->setObjectName(QStringLiteral("autoUpdateCheckBox"));

    auto *hint = new QLabel(tr("Checks the public release page at most once a day. It only notifies you; nothing is downloaded or installed."),
                            this);
    hint->setWordWrap(true);

    checkNowButton = new QPushButton(tr("Check for updates now"), this);
    checkNowButton->setObjectName(QStringLiteral("checkForUpdatesButton"));

    auto *layout = new QVBoxLayout(this);
    layout->addWidget(autoCheckBox);
    layout->addWidget(hint);
    layout->addWidget(checkNowButton);

    auto *controller = new UpdateCheckController(hostWindow);
    connect(checkNowButton, &QPushButton::clicked, controller,
            [controller, button = checkNowButton] { controller->checkManually(button); });
}

bool UpdateOptionsGroup::automaticCheckEnabled() const
{
    return autoCheckBox->isChecked();
}

void UpdateOptionsGroup::setAutomaticCheckEnabled(bool enabled)
{
    autoCheckBox->setChecked(enabled);
}

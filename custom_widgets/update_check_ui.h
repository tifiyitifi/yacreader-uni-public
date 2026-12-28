#ifndef UPDATE_CHECK_UI_H
#define UPDATE_CHECK_UI_H

#include <QGroupBox>
#include <QObject>
#include <QPointer>
#include <QString>
#include <QUrl>

class QCheckBox;
class QPushButton;
class QWidget;

namespace YACReader {
namespace AppUpdate {
class UpdateChecker;
}
} // namespace YACReader

// Drives one window's manual and automatic update checks and their dialogs.
// Parented to the host window, so an open request is cancelled with it.
class UpdateCheckController : public QObject
{
    Q_OBJECT
public:
    explicit UpdateCheckController(QWidget *hostWindow);

    void checkManually(QPushButton *button = nullptr);
    void scheduleStartupCheck(int delayMs = 2500);

private slots:
    void runStartupCheck();
    void onAvailable(const QString &latestVersion, const QUrl &pageUrl);
    void onUpToDate();
    void onFailed(const QString &detail);
    void retryStartupNotice();

private:
    void startCheck(bool startup, QPushButton *button);
    void cleanupCheck();
    void presentAvailable(const QString &latestVersion, const QUrl &pageUrl, bool startup);
    void rememberSkippedVersion(const QString &latestVersion);
    bool canShowStartupNotice() const;

    QPointer<QWidget> hostWindow;
    QPointer<QPushButton> checkButton;
    QString checkButtonText;
    bool checkButtonWasEnabled = true;
    YACReader::AppUpdate::UpdateChecker *checker = nullptr;
    bool startupCheck = false;
    bool startupNoticePending = false;
    QString pendingVersion;
    QUrl pendingPageUrl;
};

// The Options > General > Updates group shared by the reader and the library.
class UpdateOptionsGroup : public QGroupBox
{
    Q_OBJECT
public:
    explicit UpdateOptionsGroup(QWidget *hostWindow, QWidget *parent = nullptr);

    bool automaticCheckEnabled() const;
    void setAutomaticCheckEnabled(bool enabled);

private:
    QCheckBox *autoCheckBox;
    QPushButton *checkNowButton;
};

#endif // UPDATE_CHECK_UI_H

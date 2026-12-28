#ifndef HELP_ABOUT_DIALOG_H
#define HELP_ABOUT_DIALOG_H

#include "themable.h"

#include <QDialog>

#include <functional>

class QTabWidget;
class QTextBrowser;
class QPushButton;
class QShowEvent;
class UpdateCheckController;

class HelpAboutDialog : public QDialog, protected Themable
{
    Q_OBJECT
protected:
    void applyTheme(const Theme &theme) override;
    void showEvent(QShowEvent *event) override;

public:
    HelpAboutDialog(QWidget *parent = 0);
    HelpAboutDialog(const QString &pathAbout, const QString &pathHelp, QWidget *parent = 0);
    void setAdditionalSystemInfoProvider(std::function<QString()> provider);
    // The feature guide is built by the window that owns the actions, so its keys are the ones
    // in effect. The tab only exists when a provider is given (the reader, not the library).
    void setFeatureGuideProvider(std::function<QString()> provider);
public slots:
    void loadAboutInformation(const QString &path);
    void loadHelp(const QString &path);

private:
    QTabWidget *tabWidget;
    QTextBrowser *aboutText;
    QTextBrowser *helpText;
    QTextBrowser *systemInfoText;
    // reader-only tab with every feature and the keys that are bound to it
    QTextBrowser *featuresText = nullptr;
    // spread-join: reader-only tab with the limitations that were left alone.
    QTextBrowser *knownIssuesText = nullptr;
    QPushButton *changelogButton = nullptr;
    QPushButton *updateCheckButton = nullptr;
    UpdateCheckController *updateCheckController = nullptr;
    QString fileToString(const QString &path);
    void loadSystemInfo();
    void loadFeatureGuide();
    void loadKnownIssues();
    void applyHtmlTheme();

    QString aboutHtmlContent;
    QString helpHtmlContent;
    QString featuresHtmlContent;
    QString knownIssuesHtmlContent;
    std::function<QString()> additionalSystemInfoProvider;
    std::function<QString()> featureGuideProvider;
};

#endif // HELP_ABOUT_DIALOG_H

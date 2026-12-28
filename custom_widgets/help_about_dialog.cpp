#include "help_about_dialog.h"

#include "app_language_utils.h"
#include "global_info_provider.h"
#include "update_check_ui.h"
#include "whats_new_controller.h"
#include "yacreader_global.h"

#include <QApplication>
#include <QFile>
#include <QHBoxLayout>
#include <QPushButton>
#include <QScreen>
#include <QShowEvent>
#include <QTabWidget>
#include <QTextBrowser>
#include <QTextStream>
#include <QVBoxLayout>
#include <QtCore>

HelpAboutDialog::HelpAboutDialog(QWidget *parent)
    : QDialog(parent)
{
    QVBoxLayout *layout = new QVBoxLayout();

    tabWidget = new QTabWidget();

    tabWidget->addTab(aboutText = new QTextBrowser(), tr("About"));
    aboutText->setOpenExternalLinks(true);
    // aboutText->setFont(QFont("Comic Sans MS", 10)); //purisa
    tabWidget->addTab(helpText = new QTextBrowser(), tr("Help"));
    helpText->setOpenExternalLinks(true);

#ifdef YACREADER
    // spread-join: the reader keeps a numbered list of limitations that were
    // looked at and left alone on purpose. The library manager has no use for it.
    knownIssuesText = new QTextBrowser();
    tabWidget->addTab(knownIssuesText, tr("Known issues"));
#endif

    tabWidget->addTab(systemInfoText = new QTextBrowser(), tr("System info"));
    connect(tabWidget, &QTabWidget::currentChanged, this, [this](int index) {
        if (tabWidget->widget(index) == systemInfoText)
            loadSystemInfo();
    });
    // helpText->setFont(QFont("Comic Sans MS", 10));
    // helpText->setDisabled(true);
    // tabWidget->addTab(,"About Qt");

    changelogButton = new QPushButton(tr("Changelog"));
    changelogButton->setFlat(true);
    changelogButton->setCursor(Qt::PointingHandCursor);
    connect(changelogButton, &QPushButton::clicked, this, [this]() {
        YACReader::WhatsNewController().showWhatsNew(this);
    });

    updateCheckButton = new QPushButton(tr("Check for updates"));
    updateCheckButton->setObjectName(QStringLiteral("aboutCheckForUpdatesButton"));
    updateCheckButton->setFlat(true);
    updateCheckButton->setCursor(Qt::PointingHandCursor);
    updateCheckController = new UpdateCheckController(this);
    connect(updateCheckButton, &QPushButton::clicked, this, [this]() {
        updateCheckController->checkManually(updateCheckButton);
    });

    auto *cornerWidget = new QWidget(this);
    auto *cornerLayout = new QHBoxLayout(cornerWidget);
    cornerLayout->setContentsMargins(0, 0, 0, 0);
    cornerLayout->setSpacing(4);
    cornerLayout->addWidget(changelogButton);
    cornerLayout->addWidget(updateCheckButton);
    tabWidget->setCornerWidget(cornerWidget, Qt::TopRightCorner);

    layout->addWidget(tabWidget);
    layout->setContentsMargins(1, 3, 1, 1);

    setLayout(layout);

    QScreen *screen = parent != nullptr ? parent->window()->screen() : nullptr;
    if (screen == nullptr) {
        screen = QApplication::screens().constFirst();
    }

    int heightDesktopResolution = screen != nullptr ? screen->size().height() : 600;

    resize(500, heightDesktopResolution * 0.83);

    initTheme(this);
#ifdef YACREADER
    // The tab content is themed, so it is built once the theme is in place.
    loadKnownIssues();
#endif
}

HelpAboutDialog::HelpAboutDialog(const QString &pathAbout, const QString &pathHelp, QWidget *parent)
    : QDialog(parent)
{
    loadAboutInformation(pathAbout);
    loadHelp(pathHelp);
}

void HelpAboutDialog::loadAboutInformation(const QString &path)
{
    QString buildNumber = "0";

#ifdef BUILD_NUMBER
    buildNumber = BUILD_NUMBER;
#endif

    aboutHtmlContent = fileToString(YACReader::UiLanguage::localizedHelpFile(path)).arg(YACREADER_DISPLAY_VERSION, buildNumber);
    applyHtmlTheme();
}

void HelpAboutDialog::loadHelp(const QString &path)
{
    helpHtmlContent = fileToString(YACReader::UiLanguage::localizedHelpFile(path));
    applyHtmlTheme();
}

void HelpAboutDialog::loadKnownIssues()
{
    // Each item is a number and one line of text. Numbers are fixed: append new
    // issues and never renumber, so a number keeps meaning the same limitation.
    // No. 1 (right-to-left spreads not joined) was fixed once a real sample
    // showed the seam; the number stays spent. The tab is hidden while this
    // list is empty.
    struct Issue {
        int number;
        QString text;
    };
    const QVector<Issue> issues {
        { 2, tr("A hung OCR worker can freeze the reader for up to three seconds when it is stopped (timeout, model switch or exit). The recognition request has already failed before the wait, so this is a responsiveness limit, not a wrong result or data loss.") },
    };

    // An empty list is not worth a tab of its own: hide it instead of showing a
    // page that only repeats its heading.
    if (issues.isEmpty()) {
        if (knownIssuesText != nullptr) {
            const int index = tabWidget->indexOf(knownIssuesText);
            if (index >= 0) {
                tabWidget->removeTab(index);
            }
            knownIssuesText->deleteLater();
            knownIssuesText = nullptr;
        }
        knownIssuesHtmlContent.clear();
        return;
    }

    QString html = QStringLiteral("<h2 style=\"color:#302f2d\">%1</h2>").arg(tr("Known issues"));
    for (const Issue &issue : issues) {
        html += QStringLiteral("<p style=\"margin:3px 0\">%1. %2</p>")
                        .arg(issue.number)
                        .arg(issue.text);
    }
    knownIssuesHtmlContent = html;
    applyHtmlTheme();
}

void HelpAboutDialog::setAdditionalSystemInfoProvider(std::function<QString()> provider)
{
    additionalSystemInfoProvider = std::move(provider);
}

void HelpAboutDialog::setFeatureGuideProvider(std::function<QString()> provider)
{
    featureGuideProvider = std::move(provider);
    if (!featureGuideProvider || featuresText != nullptr)
        return;

    featuresText = new QTextBrowser();
    featuresText->setOpenExternalLinks(true);
    // Next to the help page: both explain the reader, the guide goes into more detail.
    tabWidget->insertTab(tabWidget->indexOf(helpText) + 1, featuresText, tr("Features"));
    loadFeatureGuide();
}

void HelpAboutDialog::loadFeatureGuide()
{
    if (featureGuideProvider == nullptr || featuresText == nullptr)
        return;

    // Built every time the dialog opens, so a shortcut that was just changed is the one shown.
    featuresHtmlContent = featureGuideProvider();
    applyHtmlTheme();
}

QString HelpAboutDialog::fileToString(const QString &path)
{
    QFile f(path);
    (void)f.open(QIODevice::ReadOnly);
    QTextStream txtS(&f);

    txtS.setEncoding(QStringConverter::Utf8);

    QString content = txtS.readAll();
    f.close();

    return content;
}

void HelpAboutDialog::loadSystemInfo()
{
    auto text = YACReader::getGlobalInfo();

    text.append("\nGRAPHIC INFORMATION\n");
    text.append(QString("Screen pixel ratio: %1\n").arg(devicePixelRatioF()));

    if (additionalSystemInfoProvider)
        text.append(additionalSystemInfoProvider());

    systemInfoText->setText(text);
}

void HelpAboutDialog::showEvent(QShowEvent *event)
{
    QDialog::showEvent(event);
    loadSystemInfo();
    // The keys may have been edited since the last time this dialog was opened.
    loadFeatureGuide();
}

void HelpAboutDialog::applyTheme(const Theme &theme)
{
    const QString linkButtonStyle = QString("QPushButton { border:none; background:transparent; color:%1;"
                                            " font-family:Arial; padding:2px 8px; }"
                                            "QPushButton:hover { text-decoration:underline; }")
                                            .arg(theme.helpAboutDialog.linkColor.name());
    if (changelogButton != nullptr) {
        changelogButton->setStyleSheet(linkButtonStyle);
    }
    if (updateCheckButton != nullptr) {
        updateCheckButton->setStyleSheet(linkButtonStyle);
    }

    applyHtmlTheme();
}

void HelpAboutDialog::applyHtmlTheme()
{
    auto helpTheme = theme.helpAboutDialog;

    // Original colors in the HTML CSS
    const QString originalHeadingColor = "#302f2d";
    const QString originalLinkColor = "#C19441";

    if (!aboutHtmlContent.isEmpty()) {
        QString themedAbout = aboutHtmlContent;
        themedAbout.replace(originalHeadingColor, helpTheme.headingColor.name(), Qt::CaseInsensitive);
        themedAbout.replace(originalLinkColor, helpTheme.linkColor.name(), Qt::CaseInsensitive);
        aboutText->setHtml(themedAbout);
        aboutText->moveCursor(QTextCursor::Start);
    }

    if (!helpHtmlContent.isEmpty()) {
        QString themedHelp = helpHtmlContent;
        themedHelp.replace(originalHeadingColor, helpTheme.headingColor.name(), Qt::CaseInsensitive);
        themedHelp.replace(originalLinkColor, helpTheme.linkColor.name(), Qt::CaseInsensitive);
        helpText->setHtml(themedHelp);
        helpText->moveCursor(QTextCursor::Start);
    }

    if (featuresText != nullptr && !featuresHtmlContent.isEmpty()) {
        QString themedFeatures = featuresHtmlContent;
        themedFeatures.replace(originalHeadingColor, helpTheme.headingColor.name(), Qt::CaseInsensitive);
        themedFeatures.replace(originalLinkColor, helpTheme.linkColor.name(), Qt::CaseInsensitive);
        featuresText->setHtml(themedFeatures);
        featuresText->moveCursor(QTextCursor::Start);
    }

    if (knownIssuesText != nullptr && !knownIssuesHtmlContent.isEmpty()) {
        QString themedKnownIssues = knownIssuesHtmlContent;
        themedKnownIssues.replace(originalHeadingColor, helpTheme.headingColor.name(), Qt::CaseInsensitive);
        themedKnownIssues.replace(originalLinkColor, helpTheme.linkColor.name(), Qt::CaseInsensitive);
        knownIssuesText->setHtml(themedKnownIssues);
        knownIssuesText->moveCursor(QTextCursor::Start);
    }
}

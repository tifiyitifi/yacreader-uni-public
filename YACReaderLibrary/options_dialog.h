#ifndef __OPTIONS_DIALOG_H
#define __OPTIONS_DIALOG_H

#include "yacreader_global.h"
#include "yacreader_options_dialog.h"

#include <QCheckBox>
#include <QComboBox>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QRadioButton>
#include <QSlider>
#include <QSpinBox>
#include <QTimeEdit>
#include <QWidget>

using namespace YACReader;

class OptionsDialog : public YACReaderOptionsDialog
{
    Q_OBJECT
public:
    OptionsDialog(QWidget *parent = nullptr);

public slots:
    void editApiKey();
    void restoreOptions(QSettings *settings) override;
    void saveOptions() override;

signals:
    // the language changed: the window saves its state, starts itself again and quits
    void restartRequested();
    // the options dialog cannot list the trash of every library by itself
    void manageTrashRequested();

private slots:
    void useBackgroundImageCheckClicked(bool checked);
    void backgroundImageOpacitySliderChanged(int value);
    void backgroundImageBlurRadiusSliderChanged(int value);
    void useCurrentComicCoverCheckClicked(bool checked);
    void numDaysToConsiderRecentChanged(int value);
    void resetToDefaults();

private:
    // General tabs
    QCheckBox *displayGlobalContinueReadingBannerCheck;
    QCheckBox *displayContinueReadingBannerCheck;
    QCheckBox *trayIconCheckbox;
    QCheckBox *startToTrayCheckbox;
    QComboBox *languageCombo;
    QLabel *restartHint;
    QPushButton *restartButton;
    QCheckBox *comicInfoXMLCheckbox;
    QSlider *recentIntervalSlider;
    QLabel *numDaysLabel;
    QLineEdit *thirdPartyReaderEdit;
    // search history (fork-only)
    QCheckBox *searchHistoryCheck;
    QSpinBox *searchHistoryMaxSpin;
    QPushButton *clearSearchHistoryButton;

    // Libraries tab
    QCheckBox *updateLibrariesAtStartupCheck;
    QCheckBox *detectChangesAutomaticallyCheck;
    QCheckBox *updateLibrariesPeriodicallyCheck;
    QComboBox *intervalComboBox;
    QCheckBox *updateLibrariesAtCertainTimeCheck;
    QTimeEdit *updateLibrariesTimeEdit;
    QCheckBox *compareModifiedDateWhenUpdatingLibrariesCheck;
    QSpinBox *pageSizeSpin;
    QSpinBox *historyMaxPagesSpin;
    QCheckBox *unifiedModeOnStartupCheck;
    QRadioButton *deleteToTrashRadio;
    QRadioButton *deleteRecycleBinRadio;
    QPushButton *manageTrashButton;

    // Grid tab
    QCheckBox *useBackgroundImageCheck;
    QCheckBox *useCurrentComicCoverCheck;
    QSlider *backgroundImageOpacitySlider;
    QSlider *backgroundImageBlurRadiusSlider;
    QLabel *opacityLabel;
    QLabel *blurLabel;
    QPushButton *resetButton;
    QCheckBox *mixFoldersAndComicsCheck;
    QCheckBox *startComicsOnNewRowCheck;

    QWidget *createGeneralTab();
    QWidget *createLibrariesTab();
    QWidget *createFlowTab();
    QWidget *createGridTab();
    QWidget *createAppearanceTab();
    // the language is read at start, so only a different one needs a restart
    void updateRestartHint();
};

#endif

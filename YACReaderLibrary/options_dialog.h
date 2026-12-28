#ifndef __OPTIONS_DIALOG_H
#define __OPTIONS_DIALOG_H

#include "ocr/ocr_capture_settings.h"
#include "reader_settings.h"
#include "yacreader_global.h"
#include "yacreader_options_dialog.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDoubleSpinBox>
#include <QLabel>
#include <QLineEdit>
#include <QPointer>
#include <QPushButton>
#include <QRadioButton>
#include <QSlider>
#include <QSpinBox>
#include <QTimeEdit>
#include <QWidget>

#include <functional>

class OverlapSlider;
class QShowEvent;
class UpdateOptionsGroup;

namespace Ocr {
class ModelManagerDialog;
class ModelStore;
}

using namespace YACReader;

class OptionsDialog : public YACReaderOptionsDialog
{
    Q_OBJECT
public:
    OptionsDialog(QWidget *parent = nullptr);

    void setOcrLibraryRootProvider(std::function<QString()> provider);
    // The folder the Open folder button opens: the chosen folder when there is
    // one, otherwise the current library's default capture folder.
    QString resolvedOcrOutputDirectory() const;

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
    UpdateOptionsGroup *updateOptions = nullptr;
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
    QWidget *createOcrTab();
    QWidget *createReaderTab();
    // the language is read at start, so only a different one needs a restart
    void updateRestartHint();

    // Reader: the reader's random-comic and basic display settings, edited in
    // the files the reader itself uses.
    void loadReaderSettings();
    void saveReaderSettings();
    void updateRandomComicWeightFields();
    RandomComicPreferences randomPreferencesFromControls() const;
    QComboBox *randomComicModeCombo = nullptr;
    QDoubleSpinBox *randomUnreadWeightSpinBox = nullptr;
    QDoubleSpinBox *randomStartedWeightSpinBox = nullptr;
    QDoubleSpinBox *randomReadWeightSpinBox = nullptr;
    QCheckBox *randomRecentCheckBox = nullptr;
    QSpinBox *randomRecentDaysSpinBox = nullptr;
    QDoubleSpinBox *randomRecentMultiplierSpinBox = nullptr;
    QSpinBox *randomHistoryLimitSpinBox = nullptr;
    QDoubleSpinBox *randomHistoryMinMultiplierSpinBox = nullptr;
    QPushButton *randomRestoreRecommendedButton = nullptr;
    QCheckBox *readerEnlargeImagesCheckBox = nullptr;
    QCheckBox *readerCoverSinglePageCheckBox = nullptr;
    QCheckBox *readerDoublePageShadowCheckBox = nullptr;
    QComboBox *readerScalingMethodCombo = nullptr;
    QCheckBox *spreadJoinCheckBox = nullptr;
    QCheckBox *spreadJoinContinuousCheckBox = nullptr;
    QComboBox *spreadSensitivityCombo = nullptr;
    OverlapSlider *maxOverlapSlider = nullptr;
    QLabel *maxOverlapValue = nullptr;
    QCheckBox *webtoonSlicingCheckBox = nullptr;
    QCheckBox *webtoonAutoEnterCheckBox = nullptr;
    QRadioButton *webtoonSaveStayRadioButton = nullptr;
    QRadioButton *webtoonSaveExitRadioButton = nullptr;
    QCheckBox *webtoonCutAskUnsavedCheckBox = nullptr;
    QLabel *webtoonCutAskHintLabel = nullptr;
    QSpinBox *webtoonCutLineOverhangSpinBox = nullptr;
    QDoubleSpinBox *webtoonPageAspectSpinBox = nullptr;
    QDoubleSpinBox *webtoonMinPanelAspectSpinBox = nullptr;
    QSpinBox *webtoonBandDriftSpinBox = nullptr;
    QSpinBox *webtoonWidthToleranceSpinBox = nullptr;
    QComboBox *webtoonGapModeComboBox = nullptr;
    QComboBox *webtoonGapMarginModeComboBox = nullptr;
    QSpinBox *webtoonGapMarginPixelsSpinBox = nullptr;
    QDoubleSpinBox *webtoonGapMarginPercentSpinBox = nullptr;
    QPushButton *webtoonRestoreRecommendedButton = nullptr;
    QPushButton *webtoonClearCacheButton = nullptr;
    QCheckBox *showTimeInInformationCheckBox = nullptr;
    QComboBox *historyPanelSideCombo = nullptr;
    QCheckBox *magnifyingGlassCircularCheckBox = nullptr;
    QCheckBox *magnifyingGlassRingCheckBox = nullptr;
    QCheckBox *magnifyingGlassEdgeEaseCheckBox = nullptr;
    QCheckBox *disableScrollAnimationsCheckBox = nullptr;
    QCheckBox *doNotTurnPageOnScrollCheckBox = nullptr;
    QCheckBox *useSingleScrollStepToTurnPageCheckBox = nullptr;
    QRadioButton *normalMouseModeRadioButton = nullptr;
    QRadioButton *leftRightNavigationMouseModeRadioButton = nullptr;
    QRadioButton *hotAreasMouseModeRadioButton = nullptr;
    QRadioButton *escapeQuitsRadioButton = nullptr;
    QRadioButton *escapeCancelsModeRadioButton = nullptr;
    QSpinBox *readerJumpStepSpinBox = nullptr;
    QSpinBox *webtoonJumpStepSpinBox = nullptr;
    QComboBox *goToDefaultFieldCombo = nullptr;
    RandomComicPreferences loadedRandomPreferences;
    ReaderSettings::DisplaySettings loadedDisplaySettings;
    ReaderSettings::SpreadJoinSettings loadedSpreadJoinSettings;
    ReaderSettings::WebtoonProcessingSettings loadedWebtoonProcessingSettings;
    ReaderSettings::GeneralReaderSettings loadedGeneralSettings;
    bool webtoonUnsavedAnswerSaves = true;
    void updateOverlapLabel(int value);
    ReaderSettings::WebtoonProcessingSettings webtoonSettingsFromControls() const;
    void applyWebtoonSettingsToControls(const ReaderSettings::WebtoonProcessingSettings &settings);
    void updateWebtoonMarginFields();
    void updateWebtoonCutAskHint();
    ReaderSettings::GeneralReaderSettings generalSettingsFromControls() const;
    void applyGeneralSettingsToControls(const ReaderSettings::GeneralReaderSettings &settings);

    // OCR: the reader's capture settings, edited in the reader's ini.
    void loadOcrSettings();
    void saveOcrSettings();
    void updateOcrDirectoryState();
    void browseOcrOutputDirectory();
    void openOcrOutputDirectory();
    void clearOcrOutputDirectory();
    void openOcrModels();
    QString ocrLibraryRoot() const;
    QLineEdit *ocrOutputEdit = nullptr;
    QPushButton *ocrBrowseOutputButton = nullptr;
    QPushButton *ocrOpenOutputButton = nullptr;
    QPushButton *ocrResetOutputButton = nullptr;
    QLabel *ocrDefaultDirectoryLabel = nullptr;
    QLineEdit *ocrTemplateEdit = nullptr;
    QComboBox *ocrConflictCombo = nullptr;
    QComboBox *ocrConversionCombo = nullptr;
    QSpinBox *ocrTextFontSizeSpin = nullptr;
    QCheckBox *ocrExitAfterSaveCheck = nullptr;
    QCheckBox *ocrBalanceFileNameCheck = nullptr;
    QSpinBox *ocrPathLengthSpin = nullptr;
    QCheckBox *ocrNoteOnRotatedPageCheck = nullptr;
    QPushButton *ocrModelsButton = nullptr;
    std::function<QString()> ocrLibraryRootProvider;
    YACReader::OcrCapture::Settings ocrLoadedSettings;
    bool ocrLoadedNoteOnTurnedPage = true;
    Ocr::ModelStore *ocrModelStore = nullptr;
    QPointer<Ocr::ModelManagerDialog> ocrModelManagerDialog;

protected:
    void showEvent(QShowEvent *event) override;
};

#endif

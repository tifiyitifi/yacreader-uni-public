#ifndef __OPTIONS_DIALOG_H
#define __OPTIONS_DIALOG_H

#include "reader_settings.h"
#include "themable.h"
#include "yacreader_global.h"
#include "yacreader_options_dialog.h"

#include <QPointer>

class QComboBox;
class QDialog;
class QDoubleSpinBox;
class QSpinBox;
class QLabel;
class QLineEdit;
class QPushButton;
class QSlider;
class QPushButton;
class QRadioButton;
class UpdateOptionsGroup;
class YACReaderSpinSliderWidget;

class OptionsDialog : public YACReaderOptionsDialog, protected Themable
{
    Q_OBJECT
public:
    OptionsDialog(QWidget *parent = nullptr);
    // spread-join: the hint spells the current key out; the shortcut editor can
    // change it while this dialog is open.
    void refreshSpreadPanelHint();
    void updateRandomComicWeightFields();

protected:
    void applyTheme(const Theme &theme) override;

private:
    // QLabel * pathLabel;
    QLineEdit *pathEdit;
    QPushButton *pathFindButton;
    QComboBox *languageCombo;
    // history: the side the panel of what was read comes from
    QComboBox *historyPanelSideCombo;

    // random comic: weighted by reading state, or uniform; the weights are relative
    QComboBox *randomComicModeCombo;
    QDoubleSpinBox *randomUnreadWeightSpinBox;
    QDoubleSpinBox *randomStartedWeightSpinBox;
    QDoubleSpinBox *randomReadWeightSpinBox;
    QCheckBox *randomRecentCheckBox;
    QSpinBox *randomRecentDaysSpinBox;
    QDoubleSpinBox *randomRecentMultiplierSpinBox;
    QSpinBox *randomHistoryLimitSpinBox;
    QDoubleSpinBox *randomHistoryMinMultiplierSpinBox;

    QLabel *restartHint;
    QPushButton *restartButton;

    QCheckBox *showTimeInInformationLabel;

    QCheckBox *circularMagnifyingGlass;
    QCheckBox *magnifyingGlassRing;
    QCheckBox *magnifyingGlassEdgeEase;

    QCheckBox *useSoftwareGoToFlow;
    QCheckBox *quickNavi;
    QCheckBox *disableShowOnMouseOver;
    QCheckBox *scaleCheckbox;
    QCheckBox *coverSPCheckBox;
    QCheckBox *doublePageShadowCheckBox;
    // spread-join: show the two halves of a page manga spread as one picture
    QCheckBox *spreadJoinCheckBox;
    QCheckBox *spreadJoinContinuousCheckBox;
    QComboBox *spreadSensitivityCombo;
    QSlider *maxOverlapSlider;
    QLabel *maxOverlapValue;
    QLabel *spreadPanelHint;
    // webtoon: turn a long strip into pages, drawing by drawing
    QCheckBox *webtoonSlicingCheckBox;
    QCheckBox *webtoonProcessingCheckBox;
    // reader: the field G opens on when it does not remember the last one
    QComboBox *goToDefaultFieldCombo;
    QRadioButton *webtoonSaveStayRadioButton;
    QRadioButton *webtoonSaveExitRadioButton;
    QCheckBox *webtoonCutAskCheckBox;
    QLabel *webtoonCutAskHint;
    QSpinBox *webtoonCutLineOverhangSpinBox;
    QSpinBox *webtoonJumpStepSpinBox;
    QSpinBox *readerJumpStepSpinBox;
    QDoubleSpinBox *webtoonPageAspectSpinBox;
    QDoubleSpinBox *webtoonMinPanelAspectSpinBox;
    QSpinBox *webtoonBandDriftSpinBox;
    QSpinBox *webtoonWidthToleranceSpinBox;
    QComboBox *webtoonGapModeComboBox;
    QComboBox *webtoonGapMarginModeComboBox;
    QSpinBox *webtoonGapMarginPixelsSpinBox;
    QDoubleSpinBox *webtoonGapMarginPercentSpinBox;

    QLabel *magGlassSizeLabel;

    QLabel *zoomLevel;

    // QLabel * slideSizeLabel;
    QSlider *slideSize;

    // QLabel * fitToWidthRatioLabel;
    // QSlider * fitToWidthRatioS;

    QLabel *backgroundColor;
    QPushButton *selectBackgroundColorButton;
    QPushButton *clearBackgroundColorButton;

    QCheckBox *doNotTurnPageOnScroll;
    QCheckBox *useSingleScrollStepToTurnPage;
    QCheckBox *disableScrollAnimations;

    YACReaderSpinSliderWidget *brightnessS;

    YACReaderSpinSliderWidget *contrastS;

    YACReaderSpinSliderWidget *gammaS;

    QColor currentColor;
    bool backgroundColorFollowsTheme = true;

    QComboBox *scalingMethodCombo;

    QRadioButton *normalMouseModeRadioButton;
    QRadioButton *leftRightNavigationMouseModeRadioButton;
    QRadioButton *hotAreasMouseModeRadioButton;

    QRadioButton *escapeQuitsRadioButton;
    QRadioButton *escapeCancelsModeRadioButton;
    UpdateOptionsGroup *updateOptions = nullptr;
    // The shared preferences as the controls last read them. Save writes only
    // fields that differ, so a change made by the library while the dialog was
    // closed or open is not overwritten by a save of another option.
    YACReader::ReaderSettings::DisplaySettings loadedSharedDisplay;
    YACReader::ReaderSettings::GeneralReaderSettings loadedSharedGeneral;
    YACReader::RandomComicPreferences loadedSharedRandom;

public slots:
    void saveOptions() override;
    void restoreOptions(QSettings *settings) override;
    void findFolder();
    void showColorDialog();
    void updateColor(const QColor &color);
    // void fitToWidthRatio(int value);
    void brightnessChanged(int value);
    void contrastChanged(int value);
    void gammaChanged(int value);
    void resetImageConfig();
    void show();
    void setFilters(int brightness, int contrast, int gamma);
    void clearBackgroundColor();

signals:
    void changedOptions();
    void changedImageOptions();
    void changedFilters(int brightness, int contrast, int gamma);
    void ocrModelManagerRequested();
    // spread-join: a switch or the overlap limit changed, so the open comic has
    // to be measured again.
    void spreadOptionsChanged();
    // webtoon: the slicing switch or the aspect ratio changed.
    void webtoonOptionsChanged();
    // void fitToWidthRatioChanged(float ratio);
    void restartRequested();

private:
    struct SharedReloadChanges {
        bool display = false;
        bool spread = false;
        bool webtoon = false;
    };
    // The saved language is only read at start, so the dialog can only offer a restart.
    void updateRestartHint();
    // Colours the value label and says "not recommended" above 20%.
    void updateOverlapLabel(int value);
    // Re-reads every control shared with the library Options from the reader's
    // file without triggering the immediate writers of those controls. Reports
    // which groups changed so show() can apply them to the open comic.
    SharedReloadChanges reloadSharedReaderSettings();
    void updateWebtoonCutAskHint();
    void updateWebtoonMarginFields();
};

#endif

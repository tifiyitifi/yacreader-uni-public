#include "options_dialog.h"

#include "app_language_utils.h"
#include "appearance_tab_widget.h"
#include "configuration.h"
#include "cut_colors_widget.h"
#include "overlap_slider.h"
#include "shortcuts_manager.h"
#include "theme_factory.h"
#include "theme_manager.h"
#include "update_check_ui.h"
#include "update_checker.h"
#include "webtoon/webtoon_cache.h"
#include "yacreader_3d_flow_config_widget.h"
#include "yacreader_global.h"
#include "yacreader_settings_widget.h"
#include "yacreader_spin_slider_widget.h"

#include <QCheckBox>
#include <QColorDialog>
#include <QComboBox>
#include <QDoubleSpinBox>
#include <QFileDialog>
#include <QGridLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPushButton>
#include <QRadioButton>
#include <QSlider>
#include <QSpinBox>
#include <QStandardItemModel>
#include <QVBoxLayout>

OptionsDialog::OptionsDialog(QWidget *parent)
    : YACReaderOptionsDialog(parent)
{
    // restoreOptions() hands the settings over; until then the saved language is unknown
    settings = nullptr;

    // The language is the one option the app only reads at start, so offer the restart
    // instead of asking for it. The button stays in place and enables itself when needed,
    // so the row does not move.
    restartHint = new QLabel(tr("Restart is needed"));
    restartHint->setVisible(false);
    restartButton = new QPushButton(tr("Save and restart"));
    restartButton->setEnabled(false);
    connect(restartButton, &QPushButton::clicked, this, [this] {
        // saveOptions() writes the language and syncs it to disk; unlike Cancel, this does
        // not only close the dialog.
        saveOptions();
        emit restartRequested();
    });

    auto settingsWidget = new YACReaderSettingsWidget();

    auto layout = new QVBoxLayout(this);

    // GENERAL -------------------------------------------

    QWidget *pageGeneral = new QWidget();
    auto layoutGeneral = new QVBoxLayout();

    QGroupBox *pathBox = new QGroupBox(tr("My comics path"));

    auto path = new QHBoxLayout();
    pathEdit = new QLineEdit();
    pathEdit->setObjectName(QStringLiteral("readerComicsPathEdit"));
    path->addWidget(pathEdit);
    path->addWidget(pathFindButton = new QPushButton(""));
    pathBox->setLayout(path);

    auto *languageBox = new QGroupBox(tr("Language"));
    auto *languageLayout = new QHBoxLayout();
    languageLayout->addWidget(new QLabel(tr("Application language")));
    languageCombo = new QComboBox(this);
    languageCombo->addItem(tr("System default"), QString());
    const auto availableLanguages = YACReader::UiLanguage::availableLanguages("yacreader");
    for (const auto &language : availableLanguages) {
        languageCombo->addItem(
                QString("%1 (%2)").arg(language.displayName, language.code), language.code);
    }
    languageLayout->addWidget(languageCombo);
    languageBox->setLayout(languageLayout);
    connect(languageCombo, &QComboBox::currentIndexChanged, this, &OptionsDialog::updateRestartHint);

    QGroupBox *displayBox = new QGroupBox(tr("Display"));
    auto displayLayout = new QHBoxLayout();
    showTimeInInformationLabel = new QCheckBox(tr("Show time in current page information label"));
    showTimeInInformationLabel->setObjectName(QStringLiteral("readerShowTimeInInformation"));
    displayLayout->addWidget(showTimeInInformationLabel);
    displayBox->setLayout(displayLayout);

    // history: the panel of what was read comes from one side of the page, as a side panel in
    // a window and as a floating list over the page in fullscreen
    auto *historyBox = new QGroupBox(tr("Reading history"));
    auto *historyLayout = new QHBoxLayout();
    historyLayout->addWidget(new QLabel(tr("Show the panel on the")));
    historyPanelSideCombo = new QComboBox(this);
    historyPanelSideCombo->setObjectName(QStringLiteral("readerHistoryPanelSide"));
    historyPanelSideCombo->addItem(tr("Left"), int(YACReader::HistoryPanelOnTheLeft));
    historyPanelSideCombo->addItem(tr("Right"), int(YACReader::HistoryPanelOnTheRight));
    historyLayout->addWidget(historyPanelSideCombo);
    historyLayout->addStretch();
    historyBox->setLayout(historyLayout);

    // random comic: weighted by reading state by default; uniform ignores the weights. The
    // setting lives in the common settings file because the library process picks the comic
    // of the unified order while this process picks the comics of a local list.
    auto *randomBox = new QGroupBox(tr("Random comic"));
    auto *randomLayout = new QVBoxLayout();
    auto *randomModeRow = new QHBoxLayout();
    randomModeRow->addWidget(new QLabel(tr("Pick by")));
    randomComicModeCombo = new QComboBox();
    randomComicModeCombo->setObjectName(QStringLiteral("randomComicModeCombo"));
    randomComicModeCombo->addItem(tr("Reading state (weighted)"), static_cast<int>(YACReader::RandomComicMode::Weighted));
    randomComicModeCombo->addItem(tr("Uniform (every comic the same chance)"), static_cast<int>(YACReader::RandomComicMode::Uniform));
    randomComicModeCombo->setToolTip(tr("Weighted favours unread comics and still keeps finished ones reachable; uniform gives every comic the same chance."));
    randomModeRow->addWidget(randomComicModeCombo, 1);
    randomLayout->addLayout(randomModeRow);

    const YACReader::RandomComicPreferences defaults;
    const auto makeWeightSpin = [](double value) {
        auto *spin = new QDoubleSpinBox();
        spin->setRange(0.0, 100.0);
        spin->setDecimals(2);
        spin->setSingleStep(0.05);
        spin->setValue(value);
        spin->setToolTip(tr("Higher weights are picked more often; 0 never picks that group"));
        return spin;
    };
    const auto addWeightRow = [randomLayout](const QString &label, QDoubleSpinBox *spin) {
        auto *row = new QHBoxLayout();
        row->addWidget(new QLabel(label));
        row->addWidget(spin, 1);
        randomLayout->addLayout(row);
    };
    randomUnreadWeightSpinBox = makeWeightSpin(defaults.unreadWeight);
    randomUnreadWeightSpinBox->setObjectName(QStringLiteral("randomUnreadWeightSpinBox"));
    randomStartedWeightSpinBox = makeWeightSpin(defaults.startedWeight);
    randomStartedWeightSpinBox->setObjectName(QStringLiteral("randomStartedWeightSpinBox"));
    randomReadWeightSpinBox = makeWeightSpin(defaults.readWeight);
    randomReadWeightSpinBox->setObjectName(QStringLiteral("randomReadWeightSpinBox"));
    addWeightRow(tr("Unread weight"), randomUnreadWeightSpinBox);
    addWeightRow(tr("Opened, not finished weight"), randomStartedWeightSpinBox);
    addWeightRow(tr("Finished weight"), randomReadWeightSpinBox);

    auto *randomHint = new QLabel(tr("A finished comic is one that reached its last page or was marked as read. "
                                     "The comic on screen is never picked. Weight 0 excludes that group; if every "
                                     "weight is 0, the random pick is uniform."));
    randomHint->setWordWrap(true);
    randomLayout->addWidget(randomHint);

    randomRecentCheckBox = new QCheckBox(tr("Favour recently updated comics"));
    randomRecentCheckBox->setObjectName(QStringLiteral("randomRecentCheckBox"));
    randomRecentCheckBox->setChecked(defaults.recentUpdateEnabled);
    randomRecentCheckBox->setToolTip(tr("Comics whose stored update time is inside the window get the multiplier below"));
    randomLayout->addWidget(randomRecentCheckBox);

    auto *recentDaysRow = new QHBoxLayout();
    recentDaysRow->addWidget(new QLabel(tr("Recently updated within")));
    randomRecentDaysSpinBox = new QSpinBox();
    randomRecentDaysSpinBox->setObjectName(QStringLiteral("randomRecentDaysSpinBox"));
    randomRecentDaysSpinBox->setRange(1, 3650);
    randomRecentDaysSpinBox->setSuffix(tr(" days"));
    randomRecentDaysSpinBox->setValue(defaults.recentUpdateDays);
    randomRecentDaysSpinBox->setToolTip(tr("How many days after its stored update time a comic still counts as recently updated"));
    recentDaysRow->addWidget(randomRecentDaysSpinBox, 1);
    randomLayout->addLayout(recentDaysRow);

    auto *recentMultiplierRow = new QHBoxLayout();
    recentMultiplierRow->addWidget(new QLabel(tr("Recently updated multiplier")));
    randomRecentMultiplierSpinBox = makeWeightSpin(defaults.recentUpdateMultiplier);
    randomRecentMultiplierSpinBox->setObjectName(QStringLiteral("randomRecentMultiplierSpinBox"));
    randomRecentMultiplierSpinBox->setSingleStep(0.5);
    randomRecentMultiplierSpinBox->setToolTip(tr("The reading-state weight of a recently updated comic is multiplied by this value"));
    recentMultiplierRow->addWidget(randomRecentMultiplierSpinBox, 1);
    randomLayout->addLayout(recentMultiplierRow);

    auto *historyLimitRow = new QHBoxLayout();
    historyLimitRow->addWidget(new QLabel(tr("Random history size")));
    randomHistoryLimitSpinBox = new QSpinBox();
    randomHistoryLimitSpinBox->setObjectName(QStringLiteral("randomHistoryLimitSpinBox"));
    randomHistoryLimitSpinBox->setRange(0, 100000);
    randomHistoryLimitSpinBox->setSingleStep(100);
    randomHistoryLimitSpinBox->setValue(defaults.historyLimit);
    randomHistoryLimitSpinBox->setToolTip(tr("How many recent random picks are remembered for the reduced weight; 0 turns the history off"));
    historyLimitRow->addWidget(randomHistoryLimitSpinBox, 1);
    randomLayout->addLayout(historyLimitRow);

    auto *historyMinRow = new QHBoxLayout();
    historyMinRow->addWidget(new QLabel(tr("Random history minimum multiplier")));
    randomHistoryMinMultiplierSpinBox = new QDoubleSpinBox();
    randomHistoryMinMultiplierSpinBox->setObjectName(QStringLiteral("randomHistoryMinMultiplierSpinBox"));
    randomHistoryMinMultiplierSpinBox->setRange(0.0, 1.0);
    randomHistoryMinMultiplierSpinBox->setDecimals(2);
    randomHistoryMinMultiplierSpinBox->setSingleStep(0.01);
    randomHistoryMinMultiplierSpinBox->setValue(defaults.historyMinMultiplier);
    randomHistoryMinMultiplierSpinBox->setToolTip(tr("Multiplier for the most recently picked comic; older records move linearly back to 1.00"));
    historyMinRow->addWidget(randomHistoryMinMultiplierSpinBox, 1);
    randomLayout->addLayout(historyMinRow);

    auto *randomHistoryHint = new QLabel(tr("Recently updated means the stored update time is inside the window. "
                                            "Randomly picked comics are remembered in the history: the newest pick gets "
                                            "the minimum multiplier and older records move linearly back to 1.00; a "
                                            "history size of 0 turns it off."));
    randomHistoryHint->setWordWrap(true);
    randomLayout->addWidget(randomHistoryHint);

    auto *restoreRandomButton = new QPushButton(tr("Restore the recommended values"));
    connect(restoreRandomButton, &QPushButton::clicked, this, [this, defaults] {
        randomComicModeCombo->setCurrentIndex(qMax(0, randomComicModeCombo->findData(static_cast<int>(defaults.mode))));
        randomUnreadWeightSpinBox->setValue(defaults.unreadWeight);
        randomStartedWeightSpinBox->setValue(defaults.startedWeight);
        randomReadWeightSpinBox->setValue(defaults.readWeight);
        randomRecentCheckBox->setChecked(defaults.recentUpdateEnabled);
        randomRecentDaysSpinBox->setValue(defaults.recentUpdateDays);
        randomRecentMultiplierSpinBox->setValue(defaults.recentUpdateMultiplier);
        randomHistoryLimitSpinBox->setValue(defaults.historyLimit);
        randomHistoryMinMultiplierSpinBox->setValue(defaults.historyMinMultiplier);
        updateRandomComicWeightFields();
    });
    randomLayout->addWidget(restoreRandomButton);
    connect(randomComicModeCombo, qOverload<int>(&QComboBox::currentIndexChanged), this, [this](int) {
        updateRandomComicWeightFields();
    });
    connect(randomRecentCheckBox, &QCheckBox::toggled, this, [this](bool) {
        updateRandomComicWeightFields();
    });
    randomBox->setLayout(randomLayout);
    updateRandomComicWeightFields();

    QGroupBox *magnifyingGlassBox = new QGroupBox(tr("Magnifying glass"));
    auto magnifyingGlassLayout = new QVBoxLayout();
    circularMagnifyingGlass = new QCheckBox(tr("Circular magnifying glass"));
    magnifyingGlassRing = new QCheckBox(tr("Draw a ring around the circular magnifying glass"));
    // The ring only applies to the circular loupe, so it is enabled only when circular is on.
    connect(circularMagnifyingGlass, &QCheckBox::toggled, magnifyingGlassRing, &QWidget::setEnabled);
    magnifyingGlassEdgeEase = new QCheckBox(tr("Ease cursor movement toward the edges"));
    magnifyingGlassLayout->addWidget(circularMagnifyingGlass);
    magnifyingGlassLayout->addWidget(magnifyingGlassRing);
    magnifyingGlassLayout->addWidget(magnifyingGlassEdgeEase);
    magnifyingGlassBox->setLayout(magnifyingGlassLayout);

    connect(pathFindButton, &QAbstractButton::clicked, this, &OptionsDialog::findFolder);

    QGroupBox *slideSizeBox = new QGroupBox(tr("\"Go to flow\" size"));
    // slideSizeLabel = new QLabel(,this);
    slideSize = new QSlider(this);
    slideSize->setMinimum(125);
    slideSize->setMaximum(350);
    slideSize->setPageStep(5);
    slideSize->setOrientation(Qt::Horizontal);
    auto slideLayout = new QHBoxLayout();
    slideLayout->addWidget(slideSize);
    slideSizeBox->setLayout(slideLayout);

    auto colorSelection = new QHBoxLayout;
    backgroundColor = new QLabel();
    QPalette pal = backgroundColor->palette();
    pal.setColor(backgroundColor->backgroundRole(), Qt::black);
    backgroundColor->setPalette(pal);
    backgroundColor->setAutoFillBackground(true);

    QGroupBox *colorBox = new QGroupBox(tr("Background color"));
    // backgroundColor->setMinimumWidth(100);
    colorSelection->addWidget(backgroundColor);
    colorSelection->addWidget(selectBackgroundColorButton = new QPushButton(tr("Choose")));
    colorSelection->addWidget(clearBackgroundColorButton = new QPushButton(tr("Clear")));
    colorSelection->setStretchFactor(backgroundColor, 1);
    colorSelection->setStretchFactor(selectBackgroundColorButton, 0);
    // colorSelection->addStretch();
    connect(selectBackgroundColorButton, &QAbstractButton::clicked, this, &OptionsDialog::showColorDialog);
    connect(clearBackgroundColorButton, &QAbstractButton::clicked, this, &OptionsDialog::clearBackgroundColor);
    colorBox->setLayout(colorSelection);

    auto scrollBox = new QGroupBox(tr("Scroll behavior"));
    auto scrollLayout = new QVBoxLayout;

    disableScrollAnimations = new QCheckBox(tr("Disable scroll animations and smooth scrolling"));
    doNotTurnPageOnScroll = new QCheckBox(tr("Do not turn page using scroll"));
    useSingleScrollStepToTurnPage = new QCheckBox(tr("Use single scroll step to turn page"));

    scrollLayout->addWidget(disableScrollAnimations);
    scrollLayout->addWidget(doNotTurnPageOnScroll);
    scrollLayout->addWidget(useSingleScrollStepToTurnPage);

    scrollBox->setLayout(scrollLayout);

    auto mouseModeBox = new QGroupBox(tr("Mouse mode"));
    auto mouseModeLayout = new QVBoxLayout();

    normalMouseModeRadioButton = new QRadioButton(tr("Only Back/Forward buttons can turn pages"));
    normalMouseModeRadioButton->setObjectName(QStringLiteral("readerMouseModeNormal"));
    leftRightNavigationMouseModeRadioButton = new QRadioButton(tr("Use the Left/Right buttons to turn pages."));
    leftRightNavigationMouseModeRadioButton->setObjectName(QStringLiteral("readerMouseModeLeftRight"));
    hotAreasMouseModeRadioButton = new QRadioButton(tr("Click the left or right half of the screen to turn pages."));
    hotAreasMouseModeRadioButton->setObjectName(QStringLiteral("readerMouseModeHotAreas"));

    mouseModeLayout->addWidget(normalMouseModeRadioButton);
    mouseModeLayout->addWidget(leftRightNavigationMouseModeRadioButton);
    mouseModeLayout->addWidget(hotAreasMouseModeRadioButton);

    mouseModeBox->setLayout(mouseModeLayout);

    auto escapeKeyBox = new QGroupBox(tr("Escape key"));
    auto escapeKeyLayout = new QVBoxLayout();

    escapeQuitsRadioButton = new QRadioButton(tr("Quit the reader"));
    escapeCancelsModeRadioButton = new QRadioButton(tr("Cancel the active mode"));

    escapeQuitsRadioButton->setToolTip(tr("Escape closes the reader, even while a mode is active."));

    // Keep this list in sync with MainWindowViewer::cancelActiveMode(), which implements the order.
    //: Tooltip listing the order in which modes are cancelled. Only the first
    //: active mode in the list is cancelled per Escape keypress.
    escapeCancelsModeRadioButton->setToolTip(tr("Escape cancels the first of these that is active:\n"
                                                "\n"
                                                "1. OCR capture\n"
                                                "2. Manual cut (asks about unsaved changes)\n"
                                                "3. Cut mode\n"
                                                "4. Magnifying glass\n"
                                                "5. Dictionary\n"
                                                "6. Go to page bar\n"
                                                "7. History\n"
                                                "8. Fullscreen\n"
                                                "\n"
                                                "If none is active, Escape does nothing."));

    escapeKeyLayout->addWidget(escapeQuitsRadioButton);
    escapeKeyLayout->addWidget(escapeCancelsModeRadioButton);

    escapeKeyBox->setLayout(escapeKeyLayout);
    addShortcutsSection(escapeKeyBox);

    auto *ocrBox = new QGroupBox(tr("OCR"));
    auto *ocrLayout = new QVBoxLayout();
    auto *ocrLabel = new QLabel(tr("Download, import, replace or delete the models used by Capture image (OCR)."), ocrBox);
    ocrLabel->setWordWrap(true);
    ocrLayout->addWidget(ocrLabel);
    auto *ocrModelsButton = new QPushButton(tr("OCR models..."), ocrBox);
    connect(ocrModelsButton, &QPushButton::clicked, this, [this] {
        emit ocrModelManagerRequested();
    });
    ocrLayout->addWidget(ocrModelsButton);
    ocrBox->setLayout(ocrLayout);

    layoutGeneral->addWidget(pathBox);
    layoutGeneral->addWidget(languageBox);
    layoutGeneral->addWidget(displayBox);
    layoutGeneral->addWidget(historyBox);
    layoutGeneral->addWidget(randomBox);
    layoutGeneral->addWidget(magnifyingGlassBox);
    // layoutGeneral->addWidget(fitBox);
    layoutGeneral->addWidget(scrollBox);
    layoutGeneral->addWidget(mouseModeBox);
    updateOptions = new UpdateOptionsGroup(this);
    layoutGeneral->addWidget(ocrBox);
    layoutGeneral->addWidget(updateOptions);
    layoutGeneral->addStretch();

    // GENERAL END ---------------------------------------

    // PAGE FLOW -----------------------------------------

    QWidget *pageFlow = new QWidget();
    auto layoutFlow = new QVBoxLayout();

    useSoftwareGoToFlow = new QCheckBox(tr("Use software-rendered \"go to flow\" (requires restart)"));
    useSoftwareGoToFlow->setToolTip(tr("Use a simple horizontal list of page thumbnails instead of the GPU-rendered 3D flow. "
                                       "Enable this if reading is not smooth on your system."));

    quickNavi = new QCheckBox(tr("Quick Navigation Mode"));
    disableShowOnMouseOver = new QCheckBox(tr("Disable mouse over activation"));

    layoutFlow->addWidget(useSoftwareGoToFlow);
    layoutFlow->addWidget(gl);
    layoutFlow->addWidget(slideSizeBox);

    layoutFlow->addWidget(quickNavi);
    layoutFlow->addWidget(disableShowOnMouseOver);
    layoutFlow->addStretch();

    // 3D flow settings do not apply to the software thumbnail strip.
    connect(useSoftwareGoToFlow, &QCheckBox::toggled, gl, &QWidget::setDisabled);

    gl->vSyncCheck->hide();

    // PAGE FLOW END -------------------------------------

    // IMAGE ADJUSTMENTS ---------------------------------

    QWidget *pageImage = new QWidget();
    auto layoutImageV = new QVBoxLayout();
    auto layoutImage = new QGridLayout();

    brightnessS = new YACReaderSpinSliderWidget(this, true);
    brightnessS->setRange(0, 100);
    // brightnessS->setText(tr("Brightness"));
    brightnessS->setTracking(false);
    connect(brightnessS, &YACReaderSpinSliderWidget::valueChanged, this, &OptionsDialog::brightnessChanged);

    contrastS = new YACReaderSpinSliderWidget(this, true);
    contrastS->setRange(0, 250);
    // contrastS->setText(tr("Contrast"));
    contrastS->setTracking(false);
    connect(contrastS, &YACReaderSpinSliderWidget::valueChanged, this, &OptionsDialog::contrastChanged);

    gammaS = new YACReaderSpinSliderWidget(this, true);
    gammaS->setRange(0, 250);
    // gammaS->setText(tr("Gamma"));
    gammaS->setTracking(false);
    connect(gammaS, &YACReaderSpinSliderWidget::valueChanged, this, &OptionsDialog::gammaChanged);
    // connect(brightnessS,SIGNAL(valueChanged(int)),this,SIGNAL(changedOptions()));

    layoutImage->addWidget(new QLabel(tr("Brightness")), 0, 0);
    layoutImage->addWidget(new QLabel(tr("Contrast")), 1, 0);
    layoutImage->addWidget(new QLabel(tr("Gamma")), 2, 0);
    layoutImage->addWidget(brightnessS, 0, 1);
    layoutImage->addWidget(contrastS, 1, 1);
    layoutImage->addWidget(gammaS, 2, 1);
    QPushButton *pushButton = new QPushButton(tr("Reset"));
    connect(pushButton, &QAbstractButton::pressed, this, &OptionsDialog::resetImageConfig);
    layoutImage->addWidget(pushButton, 3, 0);
    layoutImage->setColumnStretch(1, 1);

    QGroupBox *imageBox = new QGroupBox(tr("Image options"));
    imageBox->setLayout(layoutImage);
    layoutImageV->addWidget(imageBox);

    auto scaleBox = new QGroupBox(tr("Fit options"));
    auto scaleLayout = new QVBoxLayout();
    scaleCheckbox = new QCheckBox(tr("Enlarge images to fit width/height"));
    connect(scaleCheckbox, &QCheckBox::clicked, scaleCheckbox,
            [=, this](bool checked) {
                Configuration::getConfiguration().setEnlargeImages(checked);
                emit changedImageOptions();
            });

    scaleLayout->addWidget(scaleCheckbox);
    scaleBox->setLayout(scaleLayout);
    layoutImageV->addWidget(scaleBox);

    auto doublePageBox = new QGroupBox(tr("Double Page options"));
    auto doublePageBoxLayout = new QVBoxLayout();
    coverSPCheckBox = new QCheckBox(tr("Show covers as single page"));
    connect(coverSPCheckBox, &QCheckBox::clicked, coverSPCheckBox,
            [=, this](bool checked) {
                settings->setValue(COVER_IS_SP, checked);
                emit changedImageOptions();
            });
    doublePageShadowCheckBox = new QCheckBox(tr("Show book fold shadow"));
    connect(doublePageShadowCheckBox, &QCheckBox::clicked, doublePageShadowCheckBox,
            [this](bool checked) {
                Configuration::getConfiguration().setDoublePageShadow(checked);
                emit changedImageOptions();
            });
    // spread-join: automatic, no per comic question. Page manga only: webtoons
    // are handled by the vertical slicing feature instead.
    auto spreadBox = new QGroupBox(tr("Automatic joining"));
    auto spreadBoxLayout = new QVBoxLayout();

    spreadJoinCheckBox = new QCheckBox(tr("Join page manga spreads"));
    spreadJoinCheckBox->setToolTip(tr("Show the two halves of a spread as one picture, in single and double page mode"));
    connect(spreadJoinCheckBox, &QCheckBox::clicked, spreadJoinCheckBox,
            [this](bool checked) {
                Configuration::getConfiguration().setSpreadJoin(checked);
                emit changedImageOptions();
                emit spreadOptionsChanged();
            });

    spreadJoinContinuousCheckBox = new QCheckBox(tr("Join spreads in continuous scroll"));
    spreadJoinContinuousCheckBox->setToolTip(tr("Show the two halves of a spread as one picture while scrolling"));
    connect(spreadJoinContinuousCheckBox, &QCheckBox::clicked, spreadJoinContinuousCheckBox,
            [this](bool checked) {
                Configuration::getConfiguration().setSpreadJoinContinuous(checked);
                emit spreadOptionsChanged();
            });

    auto sensitivityRow = new QHBoxLayout();
    sensitivityRow->addWidget(new QLabel(tr("Sensitivity")));
    spreadSensitivityCombo = new QComboBox(this);
    spreadSensitivityCombo->addItem(tr("Strict"));
    spreadSensitivityCombo->addItem(tr("Balanced"));
    spreadSensitivityCombo->addItem(tr("Loose"));
    spreadSensitivityCombo->setToolTip(tr("How eager the automatic joining is. Balanced is the default: Strict misses more spreads, Loose joins doubtful pages."));
    connect(spreadSensitivityCombo, static_cast<void (QComboBox::*)(int)>(&QComboBox::currentIndexChanged), this,
            [this](int index) {
                Configuration::getConfiguration().setSpreadJoinSensitivity(index);
                emit spreadOptionsChanged();
            });
    sensitivityRow->addWidget(spreadSensitivityCombo, 1);

    // The panel is the working surface of this feature, and hiding it used to
    // feel like losing it. Say where it is and how to bring it back.
    spreadPanelHint = new QLabel(this);
    spreadPanelHint->setWordWrap(true);
    refreshSpreadPanelHint();

    auto overlapRow = new QHBoxLayout();
    overlapRow->addWidget(new QLabel(tr("Largest overlap")));
    auto *overlapSlider = new OverlapSlider();
    overlapSlider->setRange(0, 50);
    overlapSlider->setMinimumHeight(26);
    overlapSlider->setTickValues({ 12, 20, 50 });
    overlapSlider->setToolTip(tr("Largest strip the two files may share. Typical scans share 4–8%; 0 turns the overlap search off."));
    maxOverlapSlider = overlapSlider;
    overlapRow->addWidget(overlapSlider, 1);
    maxOverlapValue = new QLabel();
    maxOverlapValue->setMinimumWidth(130);
    overlapRow->addWidget(maxOverlapValue);

    // The live rescan is what makes the slider useful: it costs a book scan, so
    // it runs when the handle is let go, not on every step of the drag.
    connect(maxOverlapSlider, &QSlider::valueChanged, this, [this](int value) {
        updateOverlapLabel(value);
        if (!maxOverlapSlider->isSliderDown()) {
            Configuration::getConfiguration().setSpreadJoinMaxOverlap(value);
            emit spreadOptionsChanged();
        }
    });
    connect(maxOverlapSlider, &QSlider::sliderReleased, this, [this] {
        Configuration::getConfiguration().setSpreadJoinMaxOverlap(maxOverlapSlider->value());
        emit spreadOptionsChanged();
    });

    auto *overlapHint = new QLabel(tr("Typical scanned pages overlap by 4–8%, and the default 12% already leaves room for that. "
                                      "Raising the limit makes every book scan slower, and a real spread almost never overlaps "
                                      "more than 20%. 50% is not recommended: only raise it for a book that is known to be missed."));
    overlapHint->setWordWrap(true);

    auto *overlapCost = new QGridLayout();
    auto *costHeader = new QLabel(tr("Reference first scan"));
    QFont headerFont = costHeader->font();
    headerFont.setBold(true);
    costHeader->setFont(headerFont);
    overlapCost->addWidget(costHeader, 0, 0);
    overlapCost->addWidget(new QLabel(tr("200 pages")), 0, 1, Qt::AlignRight);
    overlapCost->addWidget(new QLabel(tr("576 pages")), 0, 2, Qt::AlignRight);
    const struct {
        QString limit;
        QString shortBook;
        QString longBook;
    } costRows[] = {
        { tr("12% (default)"), QStringLiteral("12 s"), QStringLiteral("35 s") },
        { QStringLiteral("20%"), QStringLiteral("13 s"), QStringLiteral("36 s") },
        { QStringLiteral("30%"), QStringLiteral("13 s"), QStringLiteral("36 s") },
        { tr("50% (not recommended)"), QStringLiteral("16 s"), QStringLiteral("45 s") },
    };
    int costRow = 1;
    for (const auto &entry : costRows) {
        overlapCost->addWidget(new QLabel(entry.limit), costRow, 0);
        overlapCost->addWidget(new QLabel(entry.shortBook), costRow, 1, Qt::AlignRight);
        overlapCost->addWidget(new QLabel(entry.longBook), costRow, 2, Qt::AlignRight);
        ++costRow;
    }
    auto *costNote = new QLabel(tr("Measured on the reference machine; expect about ±20% on other hardware."));
    costNote->setWordWrap(true);

    spreadBoxLayout->addWidget(spreadJoinCheckBox);
    spreadBoxLayout->addWidget(spreadJoinContinuousCheckBox);
    spreadBoxLayout->addLayout(sensitivityRow);
    spreadBoxLayout->addWidget(spreadPanelHint);
    spreadBoxLayout->addLayout(overlapRow);
    spreadBoxLayout->addWidget(overlapHint);
    spreadBoxLayout->addLayout(overlapCost);
    spreadBoxLayout->addWidget(costNote);
    spreadBox->setLayout(spreadBoxLayout);

    // webtoon: turn a long strip into page-shaped pages, drawing by drawing.
    // Independent of the page-manga joining above: a webtoon is never joined into
    // spreads, and a page manga is never cut into drawings.
    auto webtoonBox = new QGroupBox(tr("Webtoon processing"));
    auto webtoonLayout = new QVBoxLayout();

    webtoonSlicingCheckBox = new QCheckBox(tr("Convert webtoons to pages"));
    webtoonSlicingCheckBox->setToolTip(tr("Read a long vertical strip as pages, one drawing at a time"));
    webtoonSlicingCheckBox->setChecked(Configuration::getConfiguration().getWebtoonSlicing());
    connect(webtoonSlicingCheckBox, &QCheckBox::clicked, webtoonSlicingCheckBox,
            [this](bool checked) {
                Configuration::getConfiguration().setWebtoonSlicing(checked);
                emit webtoonOptionsChanged();
            });

    webtoonLayout->addWidget(webtoonSlicingCheckBox);

    // webtoon: a strip is read page by page, so opening one can go straight to
    // the mode that shows and corrects its cuts.
    webtoonProcessingCheckBox = new QCheckBox(tr("Open webtoons in processing mode"));
    webtoonProcessingCheckBox->setToolTip(tr("Show the cut lines and the source pages of a webtoon when it is opened"));
    webtoonProcessingCheckBox->setChecked(Configuration::getConfiguration().getWebtoonProcessingAutoEnter());
    connect(webtoonProcessingCheckBox, &QCheckBox::clicked, webtoonProcessingCheckBox, [this](bool checked) {
        Configuration::getConfiguration().setWebtoonProcessingAutoEnter(checked);
        emit webtoonOptionsChanged();
    });
    webtoonLayout->addWidget(webtoonProcessingCheckBox);

    // webtoon: what the save key does in the manual cut. Staying is the default:
    // the key is a save, and the two buttons of the drawing page name the exits.
    webtoonLayout->addWidget(new QLabel(tr("Ctrl+S in the manual cut")));
    webtoonSaveStayRadioButton = new QRadioButton(tr("Save and stay"));
    webtoonSaveStayRadioButton->setToolTip(tr("Write the reader's lines and stay in the manual cut"));
    webtoonSaveExitRadioButton = new QRadioButton(tr("Save and exit"));
    webtoonSaveExitRadioButton->setToolTip(tr("Write the reader's lines and leave the manual cut"));
    if (Configuration::getConfiguration().getWebtoonCutSaveAndExit()) {
        webtoonSaveExitRadioButton->setChecked(true);
    } else {
        webtoonSaveStayRadioButton->setChecked(true);
    }
    connect(webtoonSaveStayRadioButton, &QRadioButton::toggled, this, [this](bool checked) {
        if (!checked) {
            return;
        }
        Configuration::getConfiguration().setWebtoonCutSaveAndExit(false);
        emit webtoonOptionsChanged();
    });
    connect(webtoonSaveExitRadioButton, &QRadioButton::toggled, this, [this](bool checked) {
        if (!checked) {
            return;
        }
        Configuration::getConfiguration().setWebtoonCutSaveAndExit(true);
        emit webtoonOptionsChanged();
    });
    auto *saveKeyRow = new QHBoxLayout();
    saveKeyRow->addWidget(webtoonSaveStayRadioButton);
    saveKeyRow->addWidget(webtoonSaveExitRadioButton);
    saveKeyRow->addStretch();
    webtoonLayout->addLayout(saveKeyRow);

    // webtoon: the implicit exits (Escape, the manual-cut switch, closing the
    // reader) ask about a dirty session. "Do not ask again" in that question
    // clears this box; checking it here brings the question back.
    webtoonCutAskCheckBox = new QCheckBox(tr("Ask before leaving the manual cut with unsaved changes"));
    webtoonCutAskCheckBox->setToolTip(tr("Escape, the manual-cut switch and closing the reader ask whether to save, "
                                         "discard or stay when the manual cut has unsaved changes"));
    webtoonCutAskCheckBox->setChecked(Configuration::getConfiguration().getWebtoonCutAskUnsaved());
    webtoonCutAskHint = new QLabel();
    webtoonCutAskHint->setWordWrap(true);
    connect(webtoonCutAskCheckBox, &QCheckBox::clicked, this, [this](bool checked) {
        Configuration::getConfiguration().setWebtoonCutAskUnsaved(checked);
        updateWebtoonCutAskHint();
        emit webtoonOptionsChanged();
    });
    updateWebtoonCutAskHint();
    webtoonLayout->addWidget(webtoonCutAskCheckBox);
    webtoonLayout->addWidget(webtoonCutAskHint);

    // webtoon: how far a cut line of the line editor runs past the drawing.
    auto *overhangRow = new QHBoxLayout();
    overhangRow->addWidget(new QLabel(tr("Cut line overhang")));
    webtoonCutLineOverhangSpinBox = new QSpinBox();
    webtoonCutLineOverhangSpinBox->setRange(0, 200);
    webtoonCutLineOverhangSpinBox->setSuffix(tr(" px"));
    webtoonCutLineOverhangSpinBox->setValue(Configuration::getConfiguration().getWebtoonCutLineOverhang());
    webtoonCutLineOverhangSpinBox->setToolTip(tr("How far the cut lines stick out of the page on each side"));
    connect(webtoonCutLineOverhangSpinBox, qOverload<int>(&QSpinBox::valueChanged), this, [this](int pixels) {
        Configuration::getConfiguration().setWebtoonCutLineOverhang(pixels);
        emit webtoonOptionsChanged();
    });
    overhangRow->addWidget(webtoonCutLineOverhangSpinBox, 1);
    webtoonLayout->addLayout(overhangRow);

    // webtoon: the default of the relative jump, in the processing mode and in
    // the normal reader.
    const auto addJumpRow = [this, webtoonLayout](const QString &label, int value, bool webtoon) {
        auto *row = new QHBoxLayout();
        row->addWidget(new QLabel(label));
        auto *spin = new QSpinBox();
        spin->setRange(1, 999);
        spin->setValue(value);
        spin->setToolTip(tr("How many pages a relative jump moves by default"));
        if (webtoon) {
            webtoonJumpStepSpinBox = spin;
        } else {
            readerJumpStepSpinBox = spin;
        }
        connect(spin, qOverload<int>(&QSpinBox::valueChanged), this, [webtoon](int step) {
            if (webtoon) {
                Configuration::getConfiguration().setWebtoonJumpStep(step);
            } else {
                Configuration::getConfiguration().setReaderJumpStep(step);
            }
        });
        row->addWidget(spin, 1);
        webtoonLayout->addLayout(row);
    };
    addJumpRow(tr("Default jump (webtoon)"), Configuration::getConfiguration().getWebtoonJumpStep(), true);
    addJumpRow(tr("Default jump (reader)"), Configuration::getConfiguration().getReaderJumpStep(), false);

    // reader: the field the go-to window opens on. The window itself can
    // remember the last one instead, but this is the answer when it does not.
    auto *goToFieldRow = new QHBoxLayout();
    goToFieldRow->addWidget(new QLabel(tr("Go To window opens on")));
    goToDefaultFieldCombo = new QComboBox();
    goToDefaultFieldCombo->setObjectName(QStringLiteral("goToDefaultFieldCombo"));
    goToDefaultFieldCombo->addItem(tr("Page number"), 0);
    goToDefaultFieldCombo->addItem(tr("Relative jump"), 1);
    goToDefaultFieldCombo->setToolTip(tr("The field G opens on when the window does not remember the last one"));
    goToDefaultFieldCombo->setCurrentIndex(
            qMax(0, goToDefaultFieldCombo->findData(Configuration::getConfiguration().getReaderGotoDefaultField())));
    connect(goToDefaultFieldCombo, qOverload<int>(&QComboBox::currentIndexChanged), this, [this](int) {
        Configuration::getConfiguration().setReaderGotoDefaultField(goToDefaultFieldCombo->currentData().toInt());
    });
    goToFieldRow->addWidget(goToDefaultFieldCombo, 1);
    webtoonLayout->addLayout(goToFieldRow);

    auto *pageAspectRow = new QHBoxLayout();
    pageAspectRow->addWidget(new QLabel(tr("Page aspect limit")));
    webtoonPageAspectSpinBox = new QDoubleSpinBox();
    webtoonPageAspectSpinBox->setRange(0.0, 4.0);
    webtoonPageAspectSpinBox->setSingleStep(0.1);
    webtoonPageAspectSpinBox->setDecimals(1);
    webtoonPageAspectSpinBox->setValue(Configuration::getConfiguration().getWebtoonPageAspect());
    webtoonPageAspectSpinBox->setToolTip(tr("A page taller than this many times its width is cut where the "
                                            "artwork allows it: at an empty band, at a paper gutter the second "
                                            "measurement finds (even when a balloon sits in it), or at the white "
                                            "between two pictures. It never cuts through a drawing or a line of "
                                            "text; a page with no such boundary stays as tall as it is. 0 turns "
                                            "the rule off."));
    connect(webtoonPageAspectSpinBox, qOverload<double>(&QDoubleSpinBox::valueChanged), this, [this](double value) {
        Configuration::getConfiguration().setWebtoonPageAspect(value);
        emit webtoonOptionsChanged();
    });
    pageAspectRow->addWidget(webtoonPageAspectSpinBox, 1);
    webtoonLayout->addLayout(pageAspectRow);

    // webtoon: a drawing flatter than this is folded into the page next to it
    // instead of taking a page turn of its own.
    auto *minPanelRow = new QHBoxLayout();
    minPanelRow->addWidget(new QLabel(tr("Smallest drawing")));
    webtoonMinPanelAspectSpinBox = new QDoubleSpinBox();
    webtoonMinPanelAspectSpinBox->setRange(0.0, 1.0);
    webtoonMinPanelAspectSpinBox->setSingleStep(0.05);
    webtoonMinPanelAspectSpinBox->setDecimals(2);
    webtoonMinPanelAspectSpinBox->setValue(Configuration::getConfiguration().getWebtoonMinPanelAspect());
    webtoonMinPanelAspectSpinBox->setToolTip(tr("A drawing flatter than this, without the empty bands around it, "
                                                "is folded into the page next to it instead of becoming a page "
                                                "of its own; so is a drawing much smaller than both drawings "
                                                "beside it. 0 turns the rule off."));
    connect(webtoonMinPanelAspectSpinBox, qOverload<double>(&QDoubleSpinBox::valueChanged), this, [this](double value) {
        Configuration::getConfiguration().setWebtoonMinPanelAspect(value);
        emit webtoonOptionsChanged();
    });
    minPanelRow->addWidget(webtoonMinPanelAspectSpinBox, 1);
    webtoonLayout->addLayout(minPanelRow);

    // webtoon: how much an empty band may drift in brightness from one end to
    // the other. A scan's paper drifts a few levels and must still count as
    // blank; a slow gradient is a drawing and must not be a cut point.
    auto *bandDriftRow = new QHBoxLayout();
    bandDriftRow->addWidget(new QLabel(tr("Empty band drift")));
    webtoonBandDriftSpinBox = new QSpinBox();
    webtoonBandDriftSpinBox->setRange(0, 64);
    webtoonBandDriftSpinBox->setSingleStep(2);
    webtoonBandDriftSpinBox->setValue(Configuration::getConfiguration().getWebtoonBandDrift());
    webtoonBandDriftSpinBox->setToolTip(tr("How much the brightness of a band may change from one end to the "
                                           "other and still count as empty. A bigger value cuts more pages and a "
                                           "smaller one cuts fewer; 0 accepts only a perfectly even band."));
    connect(webtoonBandDriftSpinBox, qOverload<int>(&QSpinBox::valueChanged), this, [this](int value) {
        Configuration::getConfiguration().setWebtoonBandDrift(value);
        emit webtoonOptionsChanged();
    });
    bandDriftRow->addWidget(webtoonBandDriftSpinBox, 1);
    webtoonLayout->addLayout(bandDriftRow);

    auto *widthToleranceRow = new QHBoxLayout();
    widthToleranceRow->addWidget(new QLabel(tr("Page width tolerance")));
    webtoonWidthToleranceSpinBox = new QSpinBox();
    webtoonWidthToleranceSpinBox->setRange(0, 10);
    webtoonWidthToleranceSpinBox->setSingleStep(1);
    webtoonWidthToleranceSpinBox->setSuffix(QStringLiteral(" %"));
    webtoonWidthToleranceSpinBox->setValue(Configuration::getConfiguration().getWebtoonWidthTolerance());
    webtoonWidthToleranceSpinBox->setToolTip(tr("Two pages only join when their widths are this close. A gap "
                                                "would show as a step in the artwork."));
    connect(webtoonWidthToleranceSpinBox, qOverload<int>(&QSpinBox::valueChanged), this, [this](int value) {
        Configuration::getConfiguration().setWebtoonWidthTolerance(value);
        emit webtoonOptionsChanged();
    });
    widthToleranceRow->addWidget(webtoonWidthToleranceSpinBox, 1);
    webtoonLayout->addLayout(widthToleranceRow);

    // webtoon: the white between two drawings. A webtoon carries a lot of it and
    // the padding of an export sits right at the seam, so the default is to
    // compress it to a margin rather than to page through it.
    auto *gapModeRow = new QHBoxLayout();
    gapModeRow->addWidget(new QLabel(tr("Empty bands")));
    webtoonGapModeComboBox = new QComboBox();
    webtoonGapModeComboBox->addItem(tr("Compress the empty bands"));
    webtoonGapModeComboBox->addItem(tr("Keep the empty bands (cut through the middle)"));
    webtoonGapModeComboBox->setToolTip(tr("Compress drops the empty rows and keeps a small margin around each drawing. "
                                          "Keep shows the band and cuts through its middle, so each page keeps one half."));
    webtoonGapModeComboBox->setCurrentIndex(
            Configuration::getConfiguration().getWebtoonGapMode() == Webtoon::GapMode::Keep ? 1 : 0);
    connect(webtoonGapModeComboBox, qOverload<int>(&QComboBox::currentIndexChanged), this, [this](int index) {
        Configuration::getConfiguration().setWebtoonGapMode(index == 1 ? Webtoon::GapMode::Keep : Webtoon::GapMode::Compress);
        emit webtoonOptionsChanged();
    });
    gapModeRow->addWidget(webtoonGapModeComboBox, 1);
    webtoonLayout->addLayout(gapModeRow);

    // webtoon: how much blank a compressed band keeps around a drawing, and in
    // which unit. The fixed margin is the default: a webtoon is drawn edge to
    // edge, so a hairline reads better than a share of the page.
    auto *marginModeRow = new QHBoxLayout();
    marginModeRow->addWidget(new QLabel(tr("Empty band margin")));
    webtoonGapMarginModeComboBox = new QComboBox();
    webtoonGapMarginModeComboBox->addItem(tr("A fixed margin"));
    webtoonGapMarginModeComboBox->addItem(tr("A share of the page"));
    webtoonGapMarginModeComboBox->setToolTip(tr("What the blank kept around a drawing is measured in."));
    webtoonGapMarginModeComboBox->setCurrentIndex(
            Configuration::getConfiguration().getWebtoonGapMarginMode() == Webtoon::GapMarginMode::Percent ? 1 : 0);
    marginModeRow->addWidget(webtoonGapMarginModeComboBox, 1);
    webtoonLayout->addLayout(marginModeRow);

    auto *marginPixelsRow = new QHBoxLayout();
    marginPixelsRow->addWidget(new QLabel(tr("Fixed margin")));
    webtoonGapMarginPixelsSpinBox = new QSpinBox();
    webtoonGapMarginPixelsSpinBox->setRange(0, 100);
    webtoonGapMarginPixelsSpinBox->setSingleStep(1);
    webtoonGapMarginPixelsSpinBox->setSuffix(QStringLiteral(" px"));
    webtoonGapMarginPixelsSpinBox->setValue(Configuration::getConfiguration().getWebtoonGapMarginPixels());
    webtoonGapMarginPixelsSpinBox->setToolTip(tr("Stored pixels of blank kept on each side of a drawing."));
    marginPixelsRow->addWidget(webtoonGapMarginPixelsSpinBox, 1);
    webtoonLayout->addLayout(marginPixelsRow);

    auto *marginPercentRow = new QHBoxLayout();
    marginPercentRow->addWidget(new QLabel(tr("Margin share")));
    webtoonGapMarginPercentSpinBox = new QDoubleSpinBox();
    webtoonGapMarginPercentSpinBox->setRange(0.0, 10.0);
    webtoonGapMarginPercentSpinBox->setSingleStep(0.5);
    webtoonGapMarginPercentSpinBox->setDecimals(1);
    webtoonGapMarginPercentSpinBox->setSuffix(QStringLiteral(" %"));
    webtoonGapMarginPercentSpinBox->setValue(Configuration::getConfiguration().getWebtoonGapMarginPercent());
    webtoonGapMarginPercentSpinBox->setToolTip(tr("Share of the page width kept on each side of a drawing."));
    marginPercentRow->addWidget(webtoonGapMarginPercentSpinBox, 1);
    webtoonLayout->addLayout(marginPercentRow);

    connect(webtoonGapMarginModeComboBox, qOverload<int>(&QComboBox::currentIndexChanged), this,
            [this](int index) {
                Configuration::getConfiguration().setWebtoonGapMarginMode(
                        index == 1 ? Webtoon::GapMarginMode::Percent : Webtoon::GapMarginMode::Fixed);
                updateWebtoonMarginFields();
                emit webtoonOptionsChanged();
            });
    connect(webtoonGapMarginPixelsSpinBox, qOverload<int>(&QSpinBox::valueChanged), this, [this](int value) {
        Configuration::getConfiguration().setWebtoonGapMarginPixels(value);
        emit webtoonOptionsChanged();
    });
    connect(webtoonGapMarginPercentSpinBox, qOverload<double>(&QDoubleSpinBox::valueChanged), this,
            [this](double value) {
                Configuration::getConfiguration().setWebtoonGapMarginPercent(value);
                emit webtoonOptionsChanged();
            });
    updateWebtoonMarginFields();

    auto *webtoonHint = new QLabel(tr("A webtoon is recognised automatically: pages much taller than they are wide, "
                                      "with the bottom and the top of consecutive pages continuing each other. "
                                      "Each drawing becomes a page, and the bottom of one file page is joined with "
                                      "the top of the next when they are two halves of one drawing. Page manga is "
                                      "never cut. A drawing you would rather read in two steps is corrected in "
                                      "the reader's manual cut, by drawing the cut line yourself; the floating "
                                      "panel over the page carries the same settings while you read."));
    webtoonHint->setWordWrap(true);
    webtoonLayout->addWidget(webtoonHint);

    // webtoon: the values that work for most books, in one place. The reader does
    // not have to tune anything, so this is the way back from a value a developer
    // changed while looking at one book.
    auto *restoreWebtoonButton = new QPushButton(tr("Restore the recommended values"));
    restoreWebtoonButton->setToolTip(tr("The cutting values that work for most books"));
    connect(restoreWebtoonButton, &QPushButton::clicked, this, [this] {
        Configuration &configuration = Configuration::getConfiguration();
        configuration.applyWebtoonDefaults();
        webtoonPageAspectSpinBox->setValue(configuration.getWebtoonPageAspect());
        webtoonMinPanelAspectSpinBox->setValue(configuration.getWebtoonMinPanelAspect());
        webtoonBandDriftSpinBox->setValue(configuration.getWebtoonBandDrift());
        webtoonWidthToleranceSpinBox->setValue(configuration.getWebtoonWidthTolerance());
        webtoonGapModeComboBox->setCurrentIndex(
                configuration.getWebtoonGapMode() == Webtoon::GapMode::Keep ? 1 : 0);
        webtoonGapMarginModeComboBox->setCurrentIndex(
                configuration.getWebtoonGapMarginMode() == Webtoon::GapMarginMode::Percent ? 1 : 0);
        webtoonGapMarginPixelsSpinBox->setValue(configuration.getWebtoonGapMarginPixels());
        webtoonGapMarginPercentSpinBox->setValue(configuration.getWebtoonGapMarginPercent());
        updateWebtoonMarginFields();
        emit webtoonOptionsChanged();
    });
    webtoonLayout->addWidget(restoreWebtoonButton);

    auto *clearWebtoonCacheButton = new QPushButton(tr("Clear slice cache"));
    connect(clearWebtoonCacheButton, &QPushButton::clicked, this, [] {
        Webtoon::Cache::clear();
    });
    webtoonLayout->addWidget(clearWebtoonCacheButton);
    webtoonBox->setLayout(webtoonLayout);

    doublePageBoxLayout->addWidget(coverSPCheckBox);
    doublePageBoxLayout->addWidget(doublePageShadowCheckBox);
    doublePageBox->setLayout(doublePageBoxLayout);
    layoutImageV->addWidget(doublePageBox);
    layoutImageV->addWidget(spreadBox);
    layoutImageV->addWidget(webtoonBox);

    auto scalingBox = new QGroupBox(tr("Scaling"));
    auto scalingLayout = new QHBoxLayout();
    scalingLayout->addWidget(new QLabel(tr("Scaling method")));
    scalingMethodCombo = new QComboBox();
    scalingMethodCombo->setObjectName(QStringLiteral("readerScalingMethod"));
    scalingMethodCombo->addItem(tr("Nearest (fast, low quality)"));
    scalingMethodCombo->addItem(tr("Bilinear"));
    scalingMethodCombo->addItem(tr("Lanczos (better quality)"));
    scalingMethodCombo->addItem(tr("Bicubic"));
    connect(scalingMethodCombo, &QComboBox::currentIndexChanged, this, [this](int index) {
        Configuration::getConfiguration().setScalingMethod(static_cast<ScaleMethod>(index));
        emit changedImageOptions();
    });
    scalingLayout->addWidget(scalingMethodCombo);
    scalingLayout->addStretch();
    scalingBox->setLayout(scalingLayout);
    layoutImageV->addWidget(scalingBox);

    layoutImageV->addStretch();

    // IMAGE ADJUSTMENTS END -----------------------------

    pageGeneral->setLayout(layoutGeneral);
    pageFlow->setLayout(layoutFlow);
    pageImage->setLayout(layoutImageV);

    // APPEARANCE ----------------------------------------

    auto *pageAppearance = new AppearanceTabWidget(
            ThemeManager::instance().getAppearanceConfiguration(),
            ThemeManager::instance().getRepository(),
            []() { return ThemeManager::instance().getCurrentTheme().sourceJson; },
            [](const QJsonObject &json) { ThemeManager::instance().setTheme(makeTheme(json)); },
            this);
    pageAppearance->addSection(colorBox);

    // The two colours of the cut marks. They are the reader's, not a theme's:
    // switching themes must not reset them, and the library has no cut mode to
    // show them in.
    auto *cutColorsBox = new QGroupBox(tr("Cut mode colors"));
    auto *cutColorsLayout = new QVBoxLayout(cutColorsBox);
    cutColorsLayout->addWidget(new CutColorsWidget(ThemeManager::instance().getAppearanceConfiguration(), cutColorsBox));
    pageAppearance->addSection(cutColorsBox);

    // APPEARANCE END ------------------------------------

    settingsWidget->addPage(pageGeneral, tr("General"));
    settingsWidget->addPage(pageFlow, tr("Page Flow"));
    settingsWidget->addPage(pageImage, tr("Image adjustment"));
    settingsWidget->addPage(pageAppearance, tr("Appearance"));
    settingsWidget->addPage(shortcutsPage, shortcutsPage->windowTitle());

    layout->addWidget(settingsWidget);

    auto buttons = new QHBoxLayout();
    buttons->addStretch();
    buttons->addWidget(restartHint);
    buttons->addWidget(restartButton);
    buttons->addWidget(accept);
    buttons->addWidget(cancel);

    layout->addLayout(buttons);

    setLayout(layout);

    setModal(true);
    setWindowTitle(tr("Options"));

    initTheme(this);
}

void OptionsDialog::updateRestartHint()
{
    // The combo changes while it is filled, before restoreOptions() hands the settings over.
    if (settings == nullptr || languageCombo == nullptr || restartButton == nullptr)
        return;

    const auto savedLanguage = settings->value(UI_LANGUAGE).toString().trimmed();
    const auto selectedLanguage = languageCombo->currentData().toString().trimmed();
    const bool needed = savedLanguage != selectedLanguage;

    restartHint->setVisible(needed);
    restartButton->setEnabled(needed);
}

void OptionsDialog::applyTheme(const Theme &theme)
{
    pathFindButton->setIcon(theme.dialogIcons.findFolderIcon);

    if (backgroundColorFollowsTheme) {
        updateColor(theme.viewer.defaultBackgroundColor);
    }
}

void OptionsDialog::findFolder()
{
    QString s = QFileDialog::getExistingDirectory(nullptr, tr("Comics directory"), ".");
    if (!s.isEmpty()) {
        pathEdit->setText(s);
    }
}

void OptionsDialog::showColorDialog()
{
    auto color = QColorDialog::getColor(currentColor, this);
    if (!color.isValid()) {
        return;
    }

    backgroundColorFollowsTheme = false;
    updateColor(color);
}

void OptionsDialog::saveOptions()
{
    settings->setValue(GO_TO_FLOW_SIZE, QSize(static_cast<int>(slideSize->sliderPosition() / SLIDE_ASPECT_RATIO), slideSize->sliderPosition()));

    settings->setValue(PATH, pathEdit->text());

    // The reader's Options and the library's Options Reader page edit the same
    // preferences. Write only the fields whose controls differ from what this
    // dialog last read, so saving one option never replays stale copies over a
    // value another process changed in the meantime.
    YACReader::ReaderSettings::DisplaySettings display;
    display.enlargeImages = scaleCheckbox->isChecked();
    display.coverAsSinglePage = coverSPCheckBox->isChecked();
    display.doublePageShadow = doublePageShadowCheckBox->isChecked();
    display.scalingMethod = scalingMethodCombo->currentIndex();
    YACReader::ReaderSettings::saveDisplaySettings(display, loadedSharedDisplay);
    loadedSharedDisplay = display;

    YACReader::ReaderSettings::GeneralReaderSettings general;
    general.showTimeInInformation = showTimeInInformationLabel->isChecked();
    general.historyPanelSide = historyPanelSideCombo->currentData().toInt();
    general.magnifyingGlassCircular = circularMagnifyingGlass->isChecked();
    general.magnifyingGlassRing = magnifyingGlassRing->isChecked();
    general.magnifyingGlassEdgeEase = magnifyingGlassEdgeEase->isChecked();
    general.disableScrollAnimations = disableScrollAnimations->isChecked();
    general.doNotTurnPageOnScroll = doNotTurnPageOnScroll->isChecked();
    general.useSingleScrollStepToTurnPage = useSingleScrollStepToTurnPage->isChecked();
    general.mouseMode = leftRightNavigationMouseModeRadioButton->isChecked()
            ? int(YACReader::LeftRightNavigation)
            : (hotAreasMouseModeRadioButton->isChecked() ? int(YACReader::HotAreas) : int(YACReader::Normal));
    general.escapeKeyBehavior = escapeCancelsModeRadioButton->isChecked()
            ? int(YACReader::EscapeCancelsMode)
            : int(YACReader::EscapeQuits);
    general.readerJumpStep = readerJumpStepSpinBox->value();
    general.webtoonJumpStep = webtoonJumpStepSpinBox->value();
    general.goToDefaultField = goToDefaultFieldCombo->currentData().toInt();
    YACReader::ReaderSettings::saveGeneralReaderSettings(general, loadedSharedGeneral);
    loadedSharedGeneral = general;

    if (!backgroundColorFollowsTheme) {
        settings->setValue(BACKGROUND_COLOR, currentColor);
    } else {
        settings->remove(BACKGROUND_COLOR);
    }
    // settings->setValue(FIT_TO_WIDTH_RATIO,fitToWidthRatioS->sliderPosition()/100.0);
    settings->setValue(USE_SOFTWARE_GO_TO_FLOW, useSoftwareGoToFlow->isChecked());
    settings->setValue(QUICK_NAVI_MODE, quickNavi->isChecked());
    settings->setValue(DISABLE_MOUSE_OVER_GOTO_FLOW, disableShowOnMouseOver->isChecked());

    YACReader::RandomComicPreferences randomPreferences;
    randomPreferences.mode = static_cast<YACReader::RandomComicMode>(randomComicModeCombo->currentData().toInt());
    randomPreferences.unreadWeight = randomUnreadWeightSpinBox->value();
    randomPreferences.startedWeight = randomStartedWeightSpinBox->value();
    randomPreferences.readWeight = randomReadWeightSpinBox->value();
    randomPreferences.recentUpdateEnabled = randomRecentCheckBox->isChecked();
    randomPreferences.recentUpdateDays = randomRecentDaysSpinBox->value();
    randomPreferences.recentUpdateMultiplier = randomRecentMultiplierSpinBox->value();
    randomPreferences.historyLimit = randomHistoryLimitSpinBox->value();
    randomPreferences.historyMinMultiplier = randomHistoryMinMultiplierSpinBox->value();
    YACReader::saveRandomComicPreferences(randomPreferences, loadedSharedRandom);
    loadedSharedRandom = randomPreferences;

    emit changedImageOptions();

    const auto selectedLanguage = languageCombo->currentData().toString().trimmed();
    if (selectedLanguage.isEmpty())
        settings->remove(UI_LANGUAGE);
    else
        settings->setValue(UI_LANGUAGE, selectedLanguage);
    // Save and restart starts the new process before this one is gone, so the new language
    // has to be on disk before that.
    settings->sync();
    updateRestartHint();

    {
        auto updatePreferences = YACReader::AppUpdate::readUpdatePreferences();
        updatePreferences.autoCheck = updateOptions->automaticCheckEnabled();
        YACReader::AppUpdate::saveUpdatePreferences(updatePreferences);
    }

    YACReaderOptionsDialog::saveOptions();
}

void OptionsDialog::refreshSpreadPanelHint()
{
    if (spreadPanelHint == nullptr) {
        return;
    }
    const QString key = ShortcutsManager::getShortcutsManager().getShortcut(SPREAD_PANEL_ACTION_Y);
    const QString how = key.isEmpty()
            ? tr("the View menu shows or hides it")
            : tr("%1 shows or hides it").arg(key);
    spreadPanelHint->setText(tr("The floating cross-page panel carries the scan progress, both automatic join switches, "
                                "the sensitivity and the manual corrections. It shows both switches in every reading "
                                "mode. It fades while the mouse is away instead of disappearing; %1. When the automatic "
                                "check finds nothing to measure, joining the pair by hand is the way to go.")
                                     .arg(how));
}

void OptionsDialog::updateRandomComicWeightFields()
{
    if (randomComicModeCombo == nullptr || randomUnreadWeightSpinBox == nullptr)
        return;
    const bool weighted = randomComicModeCombo->currentData().toInt() == static_cast<int>(YACReader::RandomComicMode::Weighted);
    randomUnreadWeightSpinBox->setEnabled(weighted);
    randomStartedWeightSpinBox->setEnabled(weighted);
    randomReadWeightSpinBox->setEnabled(weighted);
    randomRecentCheckBox->setEnabled(weighted);
    const bool recentEnabled = weighted && randomRecentCheckBox->isChecked();
    randomRecentDaysSpinBox->setEnabled(recentEnabled);
    randomRecentMultiplierSpinBox->setEnabled(recentEnabled);
    randomHistoryLimitSpinBox->setEnabled(weighted);
    randomHistoryMinMultiplierSpinBox->setEnabled(weighted);
}

void OptionsDialog::updateWebtoonCutAskHint()
{
    if (webtoonCutAskCheckBox == nullptr || webtoonCutAskHint == nullptr) {
        return;
    }
    const bool ask = webtoonCutAskCheckBox->isChecked();
    const bool saves = Configuration::getConfiguration().getWebtoonCutUnsavedAnswer() == WebtoonCutSaves;
    webtoonCutAskHint->setText(ask ? QString()
                                   : (saves ? tr("Without asking, unsaved changes are saved.")
                                            : tr("Without asking, unsaved changes are discarded.")));
    webtoonCutAskHint->setVisible(!ask);
}

void OptionsDialog::updateWebtoonMarginFields()
{
    if (webtoonGapMarginPixelsSpinBox == nullptr || webtoonGapMarginPercentSpinBox == nullptr ||
        webtoonGapMarginModeComboBox == nullptr) {
        return;
    }
    const bool percent = webtoonGapMarginModeComboBox->currentIndex() == 1;
    webtoonGapMarginPixelsSpinBox->setEnabled(!percent);
    webtoonGapMarginPercentSpinBox->setEnabled(percent);
}

namespace {

bool sameDisplaySettings(const YACReader::ReaderSettings::DisplaySettings &left,
                         const YACReader::ReaderSettings::DisplaySettings &right)
{
    return left.enlargeImages == right.enlargeImages && left.coverAsSinglePage == right.coverAsSinglePage &&
            left.doublePageShadow == right.doublePageShadow && left.scalingMethod == right.scalingMethod;
}

bool sameSpreadJoinSettings(const YACReader::ReaderSettings::SpreadJoinSettings &left,
                            const YACReader::ReaderSettings::SpreadJoinSettings &right)
{
    return left.joinSpreads == right.joinSpreads && left.joinInContinuousScroll == right.joinInContinuousScroll &&
            left.sensitivity == right.sensitivity && left.maxOverlap == right.maxOverlap;
}

bool sameDouble(double left, double right)
{
    return qFuzzyCompare(1.0 + left, 1.0 + right);
}

bool sameWebtoonSettings(const YACReader::ReaderSettings::WebtoonProcessingSettings &left,
                         const YACReader::ReaderSettings::WebtoonProcessingSettings &right)
{
    return left.convertWebtoonsToPages == right.convertWebtoonsToPages &&
            left.openWebtoonsInProcessingMode == right.openWebtoonsInProcessingMode &&
            left.cutSaveAndExit == right.cutSaveAndExit && left.cutAskUnsaved == right.cutAskUnsaved &&
            left.cutLineOverhang == right.cutLineOverhang && sameDouble(left.pageAspectLimit, right.pageAspectLimit) &&
            sameDouble(left.minDrawingAspect, right.minDrawingAspect) && left.emptyBandDrift == right.emptyBandDrift &&
            left.pageWidthTolerance == right.pageWidthTolerance && left.gapMode == right.gapMode &&
            left.gapMarginMode == right.gapMarginMode && left.gapMarginPixels == right.gapMarginPixels &&
            sameDouble(left.gapMarginPercent, right.gapMarginPercent);
}

}

OptionsDialog::SharedReloadChanges OptionsDialog::reloadSharedReaderSettings()
{
    SharedReloadChanges changes;
    if (settings == nullptr || spreadJoinCheckBox == nullptr) {
        return changes;
    }

    const YACReader::ReaderSettings::DisplaySettings display = YACReader::ReaderSettings::loadDisplaySettings();
    const YACReader::ReaderSettings::SpreadJoinSettings spread = YACReader::ReaderSettings::loadSpreadJoinSettings();
    const YACReader::ReaderSettings::WebtoonProcessingSettings webtoon =
            YACReader::ReaderSettings::loadWebtoonProcessingSettings();
    const YACReader::ReaderSettings::GeneralReaderSettings general =
            YACReader::ReaderSettings::loadGeneralReaderSettings();
    const YACReader::RandomComicPreferences random = YACReader::randomComicPreferences();

    YACReader::ReaderSettings::DisplaySettings shownDisplay;
    shownDisplay.enlargeImages = scaleCheckbox->isChecked();
    shownDisplay.coverAsSinglePage = coverSPCheckBox->isChecked();
    shownDisplay.doublePageShadow = doublePageShadowCheckBox->isChecked();
    shownDisplay.scalingMethod = scalingMethodCombo->currentIndex();
    changes.display = !sameDisplaySettings(shownDisplay, display);

    YACReader::ReaderSettings::SpreadJoinSettings shownSpread;
    shownSpread.joinSpreads = spreadJoinCheckBox->isChecked();
    shownSpread.joinInContinuousScroll = spreadJoinContinuousCheckBox->isChecked();
    shownSpread.sensitivity = spreadSensitivityCombo->currentIndex();
    shownSpread.maxOverlap = maxOverlapSlider->value();
    changes.spread = !sameSpreadJoinSettings(shownSpread, spread);

    YACReader::ReaderSettings::WebtoonProcessingSettings shownWebtoon;
    shownWebtoon.convertWebtoonsToPages = webtoonSlicingCheckBox->isChecked();
    shownWebtoon.openWebtoonsInProcessingMode = webtoonProcessingCheckBox->isChecked();
    shownWebtoon.cutSaveAndExit = webtoonSaveExitRadioButton->isChecked();
    shownWebtoon.cutAskUnsaved = webtoonCutAskCheckBox->isChecked();
    shownWebtoon.cutLineOverhang = webtoonCutLineOverhangSpinBox->value();
    shownWebtoon.pageAspectLimit = webtoonPageAspectSpinBox->value();
    shownWebtoon.minDrawingAspect = webtoonMinPanelAspectSpinBox->value();
    shownWebtoon.emptyBandDrift = webtoonBandDriftSpinBox->value();
    shownWebtoon.pageWidthTolerance = webtoonWidthToleranceSpinBox->value();
    shownWebtoon.gapMode = webtoonGapModeComboBox->currentIndex() == 1 ? 1 : 0;
    shownWebtoon.gapMarginMode = webtoonGapMarginModeComboBox->currentIndex() == 1 ? 1 : 0;
    shownWebtoon.gapMarginPixels = webtoonGapMarginPixelsSpinBox->value();
    shownWebtoon.gapMarginPercent = webtoonGapMarginPercentSpinBox->value();
    changes.webtoon = !sameWebtoonSettings(shownWebtoon, webtoon);

    loadedSharedDisplay = display;
    loadedSharedGeneral = general;
    loadedSharedRandom = random;

    {
        const QSignalBlocker scaleBlocker(scaleCheckbox);
        const QSignalBlocker coverBlocker(coverSPCheckBox);
        const QSignalBlocker shadowBlocker(doublePageShadowCheckBox);
        const QSignalBlocker scalingBlocker(scalingMethodCombo);
        scaleCheckbox->setChecked(display.enlargeImages);
        coverSPCheckBox->setChecked(display.coverAsSinglePage);
        doublePageShadowCheckBox->setChecked(display.doublePageShadow);
        scalingMethodCombo->setCurrentIndex(qBound(YACReader::ReaderSettings::MinScalingMethod,
                                                   display.scalingMethod,
                                                   YACReader::ReaderSettings::MaxScalingMethod));
    }

    {
        const QSignalBlocker pagedBlocker(spreadJoinCheckBox);
        const QSignalBlocker continuousBlocker(spreadJoinContinuousCheckBox);
        const QSignalBlocker sensitivityBlocker(spreadSensitivityCombo);
        const QSignalBlocker overlapBlocker(maxOverlapSlider);
        spreadJoinCheckBox->setChecked(spread.joinSpreads);
        spreadJoinContinuousCheckBox->setChecked(spread.joinInContinuousScroll);
        spreadSensitivityCombo->setCurrentIndex(qBound(0, spread.sensitivity, 2));
        maxOverlapSlider->setValue(spread.maxOverlap);
        updateOverlapLabel(maxOverlapSlider->value());
    }

    {
        const QSignalBlocker slicingBlocker(webtoonSlicingCheckBox);
        const QSignalBlocker processingBlocker(webtoonProcessingCheckBox);
        const QSignalBlocker saveStayBlocker(webtoonSaveStayRadioButton);
        const QSignalBlocker saveExitBlocker(webtoonSaveExitRadioButton);
        const QSignalBlocker askBlocker(webtoonCutAskCheckBox);
        const QSignalBlocker overhangBlocker(webtoonCutLineOverhangSpinBox);
        const QSignalBlocker webtoonJumpBlocker(webtoonJumpStepSpinBox);
        const QSignalBlocker readerJumpBlocker(readerJumpStepSpinBox);
        const QSignalBlocker goToBlocker(goToDefaultFieldCombo);
        const QSignalBlocker pageAspectBlocker(webtoonPageAspectSpinBox);
        const QSignalBlocker minPanelBlocker(webtoonMinPanelAspectSpinBox);
        const QSignalBlocker bandDriftBlocker(webtoonBandDriftSpinBox);
        const QSignalBlocker toleranceBlocker(webtoonWidthToleranceSpinBox);
        const QSignalBlocker gapModeBlocker(webtoonGapModeComboBox);
        const QSignalBlocker gapMarginModeBlocker(webtoonGapMarginModeComboBox);
        const QSignalBlocker gapPixelsBlocker(webtoonGapMarginPixelsSpinBox);
        const QSignalBlocker gapPercentBlocker(webtoonGapMarginPercentSpinBox);

        webtoonSlicingCheckBox->setChecked(webtoon.convertWebtoonsToPages);
        webtoonProcessingCheckBox->setChecked(webtoon.openWebtoonsInProcessingMode);
        if (webtoon.cutSaveAndExit) {
            webtoonSaveExitRadioButton->setChecked(true);
        } else {
            webtoonSaveStayRadioButton->setChecked(true);
        }
        webtoonCutAskCheckBox->setChecked(webtoon.cutAskUnsaved);
        webtoonCutLineOverhangSpinBox->setValue(webtoon.cutLineOverhang);
        webtoonJumpStepSpinBox->setValue(general.webtoonJumpStep);
        readerJumpStepSpinBox->setValue(general.readerJumpStep);
        goToDefaultFieldCombo->setCurrentIndex(
                qMax(0, goToDefaultFieldCombo->findData(general.goToDefaultField)));
        webtoonPageAspectSpinBox->setValue(webtoon.pageAspectLimit);
        webtoonMinPanelAspectSpinBox->setValue(webtoon.minDrawingAspect);
        webtoonBandDriftSpinBox->setValue(webtoon.emptyBandDrift);
        webtoonWidthToleranceSpinBox->setValue(webtoon.pageWidthTolerance);
        webtoonGapModeComboBox->setCurrentIndex(webtoon.gapMode == 1 ? 1 : 0);
        webtoonGapMarginModeComboBox->setCurrentIndex(webtoon.gapMarginMode == 1 ? 1 : 0);
        webtoonGapMarginPixelsSpinBox->setValue(webtoon.gapMarginPixels);
        webtoonGapMarginPercentSpinBox->setValue(webtoon.gapMarginPercent);
    }
    updateWebtoonMarginFields();
    updateWebtoonCutAskHint();

    {
        const QSignalBlocker showTimeBlocker(showTimeInInformationLabel);
        const QSignalBlocker historyBlocker(historyPanelSideCombo);
        const QSignalBlocker circularBlocker(circularMagnifyingGlass);
        const QSignalBlocker ringBlocker(magnifyingGlassRing);
        const QSignalBlocker edgeBlocker(magnifyingGlassEdgeEase);
        const QSignalBlocker animationBlocker(disableScrollAnimations);
        const QSignalBlocker turnBlocker(doNotTurnPageOnScroll);
        const QSignalBlocker singleBlocker(useSingleScrollStepToTurnPage);
        const QSignalBlocker normalBlocker(normalMouseModeRadioButton);
        const QSignalBlocker leftRightBlocker(leftRightNavigationMouseModeRadioButton);
        const QSignalBlocker hotAreasBlocker(hotAreasMouseModeRadioButton);
        const QSignalBlocker escapeQuitsBlocker(escapeQuitsRadioButton);
        const QSignalBlocker escapeCancelsBlocker(escapeCancelsModeRadioButton);

        showTimeInInformationLabel->setChecked(general.showTimeInInformation);
        historyPanelSideCombo->setCurrentIndex(
                qMax(0, historyPanelSideCombo->findData(general.historyPanelSide)));
        circularMagnifyingGlass->setChecked(general.magnifyingGlassCircular);
        magnifyingGlassRing->setEnabled(general.magnifyingGlassCircular);
        magnifyingGlassRing->setChecked(general.magnifyingGlassRing);
        magnifyingGlassEdgeEase->setChecked(general.magnifyingGlassEdgeEase);
        disableScrollAnimations->setChecked(general.disableScrollAnimations);
        doNotTurnPageOnScroll->setChecked(general.doNotTurnPageOnScroll);
        useSingleScrollStepToTurnPage->setChecked(general.useSingleScrollStepToTurnPage);
        normalMouseModeRadioButton->setChecked(general.mouseMode == 0);
        leftRightNavigationMouseModeRadioButton->setChecked(general.mouseMode == 1);
        hotAreasMouseModeRadioButton->setChecked(general.mouseMode == 2);
        escapeQuitsRadioButton->setChecked(general.escapeKeyBehavior == 0);
        escapeCancelsModeRadioButton->setChecked(general.escapeKeyBehavior == 1);
    }

    {
        const QSignalBlocker modeBlocker(randomComicModeCombo);
        randomComicModeCombo->setCurrentIndex(
                qMax(0, randomComicModeCombo->findData(static_cast<int>(random.mode))));
        randomUnreadWeightSpinBox->setValue(random.unreadWeight);
        randomStartedWeightSpinBox->setValue(random.startedWeight);
        randomReadWeightSpinBox->setValue(random.readWeight);
        randomRecentCheckBox->setChecked(random.recentUpdateEnabled);
        randomRecentDaysSpinBox->setValue(random.recentUpdateDays);
        randomRecentMultiplierSpinBox->setValue(random.recentUpdateMultiplier);
        randomHistoryLimitSpinBox->setValue(random.historyLimit);
        randomHistoryMinMultiplierSpinBox->setValue(random.historyMinMultiplier);
        updateRandomComicWeightFields();
    }
    return changes;
}

void OptionsDialog::restoreOptions(QSettings *settings)
{
    YACReaderOptionsDialog::restoreOptions(settings);

    slideSize->setSliderPosition(settings->value(GO_TO_FLOW_SIZE).toSize().height());

    pathEdit->setText(settings->value(PATH).toString());

    const auto selectedLanguage = settings->value(UI_LANGUAGE).toString().trimmed();
    int languageIndex = languageCombo->findData(selectedLanguage);
    if (languageIndex < 0)
        languageIndex = 0;
    languageCombo->setCurrentIndex(languageIndex);
    updateRestartHint();

    showTimeInInformationLabel->setChecked(Configuration::getConfiguration().getShowTimeInInformation());

    historyPanelSideCombo->setCurrentIndex(historyPanelSideCombo->findData(Configuration::getConfiguration().getHistoryPanelSide()));

    {
        const auto randomPreferences = YACReader::randomComicPreferences();
        QSignalBlocker modeBlocker(randomComicModeCombo);
        randomComicModeCombo->setCurrentIndex(qMax(0, randomComicModeCombo->findData(static_cast<int>(randomPreferences.mode))));
        randomUnreadWeightSpinBox->setValue(randomPreferences.unreadWeight);
        randomStartedWeightSpinBox->setValue(randomPreferences.startedWeight);
        randomReadWeightSpinBox->setValue(randomPreferences.readWeight);
        randomRecentCheckBox->setChecked(randomPreferences.recentUpdateEnabled);
        randomRecentDaysSpinBox->setValue(randomPreferences.recentUpdateDays);
        randomRecentMultiplierSpinBox->setValue(randomPreferences.recentUpdateMultiplier);
        randomHistoryLimitSpinBox->setValue(randomPreferences.historyLimit);
        randomHistoryMinMultiplierSpinBox->setValue(randomPreferences.historyMinMultiplier);
        updateRandomComicWeightFields();
    }

    circularMagnifyingGlass->setChecked(Configuration::getConfiguration().getMagnifyingGlassCircular());
    magnifyingGlassRing->setChecked(Configuration::getConfiguration().getMagnifyingGlassRing());
    magnifyingGlassRing->setEnabled(circularMagnifyingGlass->isChecked());
    magnifyingGlassEdgeEase->setChecked(Configuration::getConfiguration().getMagnifyingGlassEdgeEase());

    backgroundColorFollowsTheme = !settings->contains(BACKGROUND_COLOR);
    updateColor(backgroundColorFollowsTheme
                        ? theme.viewer.defaultBackgroundColor
                        : settings->value(BACKGROUND_COLOR).value<QColor>());
    // fitToWidthRatioS->setSliderPosition(settings->value(FIT_TO_WIDTH_RATIO).toFloat()*100);

    useSoftwareGoToFlow->setChecked(settings->value(USE_SOFTWARE_GO_TO_FLOW, false).toBool());
    quickNavi->setChecked(settings->value(QUICK_NAVI_MODE).toBool());
    disableShowOnMouseOver->setChecked(settings->value(DISABLE_MOUSE_OVER_GOTO_FLOW).toBool());

    brightnessS->setValue(settings->value(BRIGHTNESS, 0).toInt());
    contrastS->setValue(settings->value(CONTRAST, 100).toInt());
    gammaS->setValue(settings->value(GAMMA, 100).toInt());

    scaleCheckbox->setChecked(settings->value(ENLARGE_IMAGES, true).toBool());
    coverSPCheckBox->setChecked(settings->value(COVER_IS_SP, true).toBool());
    doublePageShadowCheckBox->setChecked(Configuration::getConfiguration().getDoublePageShadow());
    spreadJoinCheckBox->setChecked(Configuration::getConfiguration().getSpreadJoin());
    spreadJoinContinuousCheckBox->setChecked(Configuration::getConfiguration().getSpreadJoinContinuous());
    {
        QSignalBlocker blocker(spreadSensitivityCombo);
        // 3 is the retired "Custom" value, which behaved as Balanced.
        const int level = Configuration::getConfiguration().getSpreadJoinSensitivity();
        spreadSensitivityCombo->setCurrentIndex(level == 3 ? 1 : qBound(0, level, 2));
    }
    {
        QSignalBlocker blocker(maxOverlapSlider);
        maxOverlapSlider->setValue(Configuration::getConfiguration().getSpreadJoinMaxOverlap());
    }
    updateOverlapLabel(maxOverlapSlider->value());

    doNotTurnPageOnScroll->setChecked(settings->value(DO_NOT_TURN_PAGE_ON_SCROLL, false).toBool());
    useSingleScrollStepToTurnPage->setChecked(settings->value(USE_SINGLE_SCROLL_STEP_TO_TURN_PAGE, false).toBool());

#ifdef Q_OS_MACOS
    auto defaultDisableScrollAnimationsValue = true;
#else
    auto defaultDisableScrollAnimationsValue = false;
#endif
    disableScrollAnimations->setChecked(settings->value(DISABLE_SCROLL_ANIMATION, defaultDisableScrollAnimationsValue).toBool());

    {
        QSignalBlocker blocker(scalingMethodCombo);
        scalingMethodCombo->setCurrentIndex(static_cast<int>(Configuration::getConfiguration().getScalingMethod()));
    }

    auto mouseMode = Configuration::getConfiguration().getMouseMode();

    switch (mouseMode) {
    case Normal:
        normalMouseModeRadioButton->setChecked(true);
        break;
    case LeftRightNavigation:
        leftRightNavigationMouseModeRadioButton->setChecked(true);
        break;
    case HotAreas:
        hotAreasMouseModeRadioButton->setChecked(true);
        break;
    }

    if (Configuration::getConfiguration().getEscapeKeyBehavior() == EscapeCancelsMode)
        escapeCancelsModeRadioButton->setChecked(true);
    else
        escapeQuitsRadioButton->setChecked(true);

    updateOptions->setAutomaticCheckEnabled(YACReader::AppUpdate::readUpdatePreferences().autoCheck);
    loadedSharedDisplay = YACReader::ReaderSettings::loadDisplaySettings();
    loadedSharedGeneral = YACReader::ReaderSettings::loadGeneralReaderSettings();
    loadedSharedRandom = YACReader::randomComicPreferences();
}

void OptionsDialog::updateOverlapLabel(int value)
{
    const bool notRecommended = value > 20;
    maxOverlapValue->setText(notRecommended
                                     ? tr("%1% (not recommended)").arg(value)
                                     : tr("%1%").arg(value));
    // An empty stylesheet restores the colour the theme gives the label.
    maxOverlapValue->setStyleSheet(notRecommended ? QStringLiteral("color:#c0392b;font-weight:bold;") : QString());
}

void OptionsDialog::updateColor(const QColor &color)
{
    QPalette pal = backgroundColor->palette();
    pal.setColor(backgroundColor->backgroundRole(), color);
    backgroundColor->setPalette(pal);
    backgroundColor->setAutoFillBackground(true);
    currentColor = color;

    emit changedOptions();
}

void OptionsDialog::brightnessChanged(int value)
{
    QSettings settings(YACReader::getSettingsPath() + "/YACReader.ini", QSettings::IniFormat);
    settings.setValue(BRIGHTNESS, value);
    emit changedFilters(brightnessS->getValue(), contrastS->getValue(), gammaS->getValue());
    // emit(changedImageOptions());
}

void OptionsDialog::contrastChanged(int value)
{
    QSettings settings(YACReader::getSettingsPath() + "/YACReader.ini", QSettings::IniFormat);
    settings.setValue(CONTRAST, value);
    emit changedFilters(brightnessS->getValue(), contrastS->getValue(), gammaS->getValue());
    /// emit(changedImageOptions());
}

void OptionsDialog::gammaChanged(int value)
{
    QSettings settings(YACReader::getSettingsPath() + "/YACReader.ini", QSettings::IniFormat);
    settings.setValue(GAMMA, value);
    emit changedFilters(brightnessS->getValue(), contrastS->getValue(), gammaS->getValue());
    // emit(changedImageOptions());
}

void OptionsDialog::resetImageConfig()
{
    brightnessS->setValue(0);
    contrastS->setValue(100);
    gammaS->setValue(100);
    QSettings settings(YACReader::getSettingsPath() + "/YACReader.ini", QSettings::IniFormat);
    settings.setValue(BRIGHTNESS, 0);
    settings.setValue(CONTRAST, 100);
    settings.setValue(GAMMA, 100);
    emit changedFilters(brightnessS->getValue(), contrastS->getValue(), gammaS->getValue());
    // emit(changedImageOptions());
}

void OptionsDialog::show()
{
    // The library's Options Reader page and the cross-page block write the same
    // reader settings in another process, and this dialog is kept alive between
    // openings. Re-read the file and every shared control instead of showing
    // what was loaded at start-up or replaying it on Save.
    if (settings != nullptr) {
        settings->sync();
    }
    const SharedReloadChanges changed = reloadSharedReaderSettings();
    updateOptions->setAutomaticCheckEnabled(YACReader::AppUpdate::readUpdatePreferences().autoCheck);
    QDialog::show();
    // The library or the cross-page block can change these while the dialog is
    // closed. Apply what changed to the open comic now instead of leaving the
    // dialog showing a value the reader still ignores until Save.
    if (changed.display) {
        emit changedImageOptions();
    }
    if (changed.spread) {
        emit spreadOptionsChanged();
    }
    if (changed.webtoon) {
        emit webtoonOptionsChanged();
    }
}

void OptionsDialog::setFilters(int brightness, int contrast, int gamma)
{
    if (brightness != -1)
        brightnessS->setValue(brightness);
    else
        brightnessS->setValue(0);
    if (contrast != -1)
        contrastS->setValue(contrast);
    else
        contrastS->setValue(100);
    if (gamma != -1)
        gammaS->setValue(gamma);
    else
        gammaS->setValue(100);
}

void OptionsDialog::clearBackgroundColor()
{
    backgroundColorFollowsTheme = true;
    settings->remove(BACKGROUND_COLOR);

    updateColor(theme.viewer.defaultBackgroundColor);
}

#include "options_dialog.h"

#include "api_key_dialog.h"
#include "app_language_utils.h"
#include "appearance_tab_widget.h"
#include "search_history/search_history_store.h"
#include "theme_factory.h"
#include "theme_manager.h"
#include "yacreader_3d_flow_config_widget.h"
#include "yacreader_global_gui.h"
#include "yacreader_settings_widget.h"

#include <QGroupBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QLayout>
#include <QMessageBox>
#include <QSettings>
#include <QToolButton>
#include <QVBoxLayout>

FlowType flowType = Strip;

OptionsDialog::OptionsDialog(QWidget *parent)
    : YACReaderOptionsDialog(parent)
{
    // restoreOptions() hands the settings over; until then the chosen language is unknown
    settings = nullptr;

    // The language is the one option the app only reads at start, so offer the restart
    // instead of asking for it. The button stays in place and enables itself when needed,
    // so the row does not move.
    restartHint = new QLabel(tr("Restart is needed"));
    restartHint->setVisible(false);
    restartButton = new QPushButton(tr("Save and restart"));
    restartButton->setEnabled(false);
    connect(restartButton, &QPushButton::clicked, this, [this] {
        // saveOptions() writes the language, the unified settings and syncs them to disk;
        // unlike Cancel, this does not only close the dialog.
        saveOptions();
        emit restartRequested();
    });

    auto generalW = createGeneralTab();
    auto librariesW = createLibrariesTab();
    auto comicFlowW = createFlowTab();
    auto gridViewW = createGridTab();

    auto appearanceW = createAppearanceTab();

    auto settingsWidget = new YACReaderSettingsWidget();
    settingsWidget->addPage(generalW, tr("General"));
    settingsWidget->addPage(librariesW, tr("Libraries"));
    settingsWidget->addPage(comicFlowW, tr("Comic Flow"));
    settingsWidget->addPage(gridViewW, tr("Grid view"));
    settingsWidget->addPage(appearanceW, tr("Appearance"));
    settingsWidget->addPage(shortcutsPage, shortcutsPage->windowTitle());

    auto buttons = new QHBoxLayout();
    buttons->addStretch();
    buttons->addWidget(restartHint);
    buttons->addWidget(restartButton);
    buttons->addWidget(accept);
    buttons->addWidget(cancel);

    auto layout = new QVBoxLayout(this);
    layout->addWidget(settingsWidget);
    layout->addLayout(buttons);
    setLayout(layout);
    setModal(true);
    setWindowTitle(tr("Options"));
}

void OptionsDialog::editApiKey()
{
    ApiKeyDialog d;
    d.exec();
}

void OptionsDialog::restoreOptions(QSettings *settings)
{
    YACReaderOptionsDialog::restoreOptions(settings);

    const auto selectedLanguage = settings->value(UI_LANGUAGE).toString().trimmed();
    int languageIndex = languageCombo->findData(selectedLanguage);
    if (languageIndex < 0)
        languageIndex = 0;
    languageCombo->setCurrentIndex(languageIndex);
    updateRestartHint();

    trayIconCheckbox->setChecked(settings->value(CLOSE_TO_TRAY, false).toBool());
    startToTrayCheckbox->setChecked(settings->value(START_TO_TRAY, false).toBool());
    startToTrayCheckbox->setEnabled(trayIconCheckbox->isChecked());

    comicInfoXMLCheckbox->setChecked(settings->value(IMPORT_COMIC_INFO_XML_METADATA, false).toBool());

    recentIntervalSlider->setValue(settings->value(NUM_DAYS_TO_CONSIDER_RECENT, 1).toInt());

    bool useBackgroundImage = settings->value(USE_BACKGROUND_IMAGE_IN_GRID_VIEW, true).toBool();

    useBackgroundImageCheck->setChecked(useBackgroundImage);
    backgroundImageOpacitySlider->setValue(settings->value(OPACITY_BACKGROUND_IMAGE_IN_GRID_VIEW, 0.2).toFloat() * 100);
    backgroundImageBlurRadiusSlider->setValue(settings->value(BLUR_RADIUS_BACKGROUND_IMAGE_IN_GRID_VIEW, 75).toInt());
    useCurrentComicCoverCheck->setChecked(settings->value(USE_SELECTED_COMIC_COVER_AS_BACKGROUND_IMAGE_IN_GRID_VIEW, false).toBool());

    backgroundImageOpacitySlider->setVisible(useBackgroundImage);
    backgroundImageBlurRadiusSlider->setVisible(useBackgroundImage);
    opacityLabel->setVisible(useBackgroundImage);
    blurLabel->setVisible(useBackgroundImage);
    useCurrentComicCoverCheck->setVisible(useBackgroundImage);

    displayGlobalContinueReadingBannerCheck->setChecked(settings->value(DISPLAY_GLOBAL_CONTINUE_READING_IN_GRID_VIEW, true).toBool());
    displayContinueReadingBannerCheck->setChecked(settings->value(DISPLAY_CONTINUE_READING_IN_GRID_VIEW, true).toBool());
    mixFoldersAndComicsCheck->setChecked(settings->value(COMICS_GRID_MIX_FOLDERS_AND_COMICS, true).toBool());
    startComicsOnNewRowCheck->setChecked(settings->value(COMICS_GRID_START_COMICS_ON_NEW_ROW, false).toBool());
    startComicsOnNewRowCheck->setEnabled(mixFoldersAndComicsCheck->isChecked());

    updateLibrariesAtStartupCheck->setChecked(settings->value(UPDATE_LIBRARIES_AT_STARTUP, false).toBool());
    detectChangesAutomaticallyCheck->setChecked(settings->value(DETECT_CHANGES_IN_LIBRARIES_AUTOMATICALLY, false).toBool());
    updateLibrariesPeriodicallyCheck->setChecked(settings->value(UPDATE_LIBRARIES_PERIODICALLY, false).toBool());
    intervalComboBox->setCurrentIndex(settings->value(UPDATE_LIBRARIES_PERIODICALLY_INTERVAL, static_cast<typename std::underlying_type<YACReader::LibrariesUpdateInterval>::type>(LibrariesUpdateInterval::Hours2)).toInt());
    updateLibrariesAtCertainTimeCheck->setChecked(settings->value(UPDATE_LIBRARIES_AT_CERTAIN_TIME, false).toBool());
    updateLibrariesTimeEdit->setTime(settings->value(UPDATE_LIBRARIES_AT_CERTAIN_TIME_TIME, "00:00").toTime());

    compareModifiedDateWhenUpdatingLibrariesCheck->setChecked(settings->value(COMPARE_MODIFIED_DATE_ON_LIBRARY_UPDATES, false).toBool());

    // paging: one page size for both paged lists. A value saved before the setting was shared
    // lives under the old keys, so they are read before the default.
    pageSizeSpin->setValue(settings->value(LIBRARY_PAGE_SIZE,
                                           settings->value(UNIFIED_PAGE_SIZE,
                                                           settings->value(HISTORY_PAGE_SIZE, PageSizeDefault)))
                                   .toInt());
    historyMaxPagesSpin->setValue(settings->value(HISTORY_MAX_PAGES, HistoryMaxPagesDefault).toInt());
    unifiedModeOnStartupCheck->setChecked(settings->value(UNIFIED_MODE_ON_STARTUP, false).toBool());

    const auto deletePreferences = YACReader::deletePreferences();
    deleteToTrashRadio->setChecked(deletePreferences.policy == YACReader::DeletePolicy::Trash);
    deleteRecycleBinRadio->setChecked(deletePreferences.policy == YACReader::DeletePolicy::RecycleBin);

    thirdPartyReaderEdit->setText(settings->value(THIRD_PARTY_READER_COMMAND, "").toString());

    const bool searchHistoryEnabled = settings->value(SearchHistory::EnabledKey, true).toBool();
    searchHistoryCheck->setChecked(searchHistoryEnabled);
    searchHistoryMaxSpin->setValue(settings->value(SearchHistory::MaxItemsKey, SearchHistory::DefaultMaxItems).toInt());
    searchHistoryMaxSpin->setEnabled(searchHistoryEnabled);
    clearSearchHistoryButton->setEnabled(searchHistoryEnabled);
}

void OptionsDialog::saveOptions()
{
    const auto selectedLanguage = languageCombo->currentData().toString().trimmed();
    if (selectedLanguage.isEmpty())
        settings->remove(UI_LANGUAGE);
    else
        settings->setValue(UI_LANGUAGE, selectedLanguage);

    settings->setValue(THIRD_PARTY_READER_COMMAND, thirdPartyReaderEdit->text());

    // Both keys are also written on change; repeating them here makes Save flush them to
    // disk even if a widget missed the change. The old page-size keys are dropped: the value
    // they held has been read into the shared one.
    settings->setValue(LIBRARY_PAGE_SIZE, pageSizeSpin->value());
    const int historyMaxPages = historyMaxPagesSpin->value();
    settings->setValue(HISTORY_MAX_PAGES, historyMaxPages);
    settings->remove(UNIFIED_PAGE_SIZE);
    settings->remove(HISTORY_PAGE_SIZE);
    settings->setValue(UNIFIED_MODE_ON_STARTUP, unifiedModeOnStartupCheck->isChecked());
    settings->setValue(SearchHistory::EnabledKey, searchHistoryCheck->isChecked());
    settings->setValue(SearchHistory::MaxItemsKey, searchHistoryMaxSpin->value());
    settings->sync();

    YACReader::DeletePreferences deletePreferences;
    deletePreferences.policy = deleteRecycleBinRadio->isChecked() ? YACReader::DeletePolicy::RecycleBin : YACReader::DeletePolicy::Trash;
    YACReader::saveDeletePreferences(deletePreferences);

    // a normal Save writes the language too, so the hint has to follow the new value
    updateRestartHint();

    YACReaderOptionsDialog::saveOptions();
}

void OptionsDialog::updateRestartHint()
{
    // The combo changes while it is being filled, before restoreOptions() hands the settings
    // over.
    if (settings == nullptr || languageCombo == nullptr || restartButton == nullptr)
        return;

    const auto savedLanguage = settings->value(UI_LANGUAGE).toString().trimmed();
    const auto selectedLanguage = languageCombo->currentData().toString().trimmed();
    const bool needed = savedLanguage != selectedLanguage;

    restartHint->setVisible(needed);
    restartButton->setEnabled(needed);
}

void OptionsDialog::useBackgroundImageCheckClicked(bool checked)
{
    settings->setValue(USE_BACKGROUND_IMAGE_IN_GRID_VIEW, checked);

    backgroundImageOpacitySlider->setVisible(checked);
    backgroundImageBlurRadiusSlider->setVisible(checked);
    opacityLabel->setVisible(checked);
    blurLabel->setVisible(checked);
    useCurrentComicCoverCheck->setVisible(checked);

    emit optionsChanged();
}

void OptionsDialog::backgroundImageOpacitySliderChanged(int value)
{
    settings->setValue(OPACITY_BACKGROUND_IMAGE_IN_GRID_VIEW, value / 100.0);

    emit optionsChanged();
}

void OptionsDialog::backgroundImageBlurRadiusSliderChanged(int value)
{
    settings->setValue(BLUR_RADIUS_BACKGROUND_IMAGE_IN_GRID_VIEW, value);

    emit optionsChanged();
}

void OptionsDialog::useCurrentComicCoverCheckClicked(bool checked)
{
    settings->setValue(USE_SELECTED_COMIC_COVER_AS_BACKGROUND_IMAGE_IN_GRID_VIEW, checked);

    emit optionsChanged();
}

void OptionsDialog::numDaysToConsiderRecentChanged(int value)
{
    settings->setValue(NUM_DAYS_TO_CONSIDER_RECENT, value);

    numDaysLabel->setText(QString("%1").arg(value));

    emit optionsChanged();
}

void OptionsDialog::resetToDefaults()
{
    settings->setValue(OPACITY_BACKGROUND_IMAGE_IN_GRID_VIEW, 0.2);
    settings->setValue(BLUR_RADIUS_BACKGROUND_IMAGE_IN_GRID_VIEW, 75);
    settings->setValue(USE_SELECTED_COMIC_COVER_AS_BACKGROUND_IMAGE_IN_GRID_VIEW, false);

    restoreOptions(settings);

    emit optionsChanged();
}

QWidget *OptionsDialog::createGeneralTab()
{
    auto *languageBox = new QGroupBox(tr("Language"));
    auto *languageLayout = new QHBoxLayout();
    languageLayout->addWidget(new QLabel(tr("Application language")));
    languageCombo = new QComboBox(this);
    languageCombo->addItem(tr("System default"), QString());
    const auto availableLanguages = YACReader::UiLanguage::availableLanguages("yacreaderlibrary");
    for (const auto &language : availableLanguages) {
        languageCombo->addItem(
                QString("%1 (%2)").arg(language.displayName, language.code), language.code);
    }
    languageLayout->addWidget(languageCombo);
    connect(languageCombo, &QComboBox::currentIndexChanged, this, &OptionsDialog::updateRestartHint);
    languageBox->setLayout(languageLayout);

    // Tray icon settings
    QGroupBox *trayIconBox = new QGroupBox(tr("Tray icon settings (experimental)"));
    QVBoxLayout *trayLayout = new QVBoxLayout();

    trayIconCheckbox = new QCheckBox(tr("Close to tray"));
    startToTrayCheckbox = new QCheckBox(tr("Start in the system tray"));

    connect(trayIconCheckbox, &QCheckBox::clicked, this,
            [=, this](bool checked) {
                settings->setValue(CLOSE_TO_TRAY, checked);
                startToTrayCheckbox->setEnabled(checked);
                emit optionsChanged();
            });
    connect(startToTrayCheckbox, &QCheckBox::clicked, this,
            [=, this](bool checked) {
                settings->setValue(START_TO_TRAY, checked);
            });

    trayLayout->addWidget(trayIconCheckbox);
    trayLayout->addWidget(startToTrayCheckbox);
    trayIconBox->setLayout(trayLayout);

    auto apiKeyLayout = new QVBoxLayout();
    auto apiKeyButton = new QPushButton(tr("Edit Comic Vine API key"));
    apiKeyLayout->addWidget(apiKeyButton);

    auto apiKeyBox = new QGroupBox(tr("Comic Vine API key"));
    apiKeyBox->setLayout(apiKeyLayout);

    connect(apiKeyButton, &QAbstractButton::clicked, this, &OptionsDialog::editApiKey);

    auto comicInfoXMLBox = new QGroupBox(tr("ComicInfo.xml legacy support"));

    comicInfoXMLCheckbox = new QCheckBox(tr("Import metadata from ComicInfo.xml when adding new comics"));
    connect(comicInfoXMLCheckbox, &QCheckBox::clicked, this,
            [=, this](bool checked) {
                settings->setValue(IMPORT_COMIC_INFO_XML_METADATA, checked);
            });

    auto comicInfoXMLBoxLayout = new QVBoxLayout();
    comicInfoXMLBoxLayout->addWidget(comicInfoXMLCheckbox);
    comicInfoXMLBox->setLayout(comicInfoXMLBoxLayout);

    auto recentlyAddedBox = new QGroupBox(tr("Consider 'recent' items added or updated since X days ago"));
    recentIntervalSlider = new QSlider(Qt::Horizontal);
    recentIntervalSlider->setRange(1, 30);
    auto recentlyAddedLayout = new QHBoxLayout();
    numDaysLabel = new QLabel();
    numDaysLabel->setMidLineWidth(50);
    recentlyAddedLayout->addWidget(numDaysLabel);
    recentlyAddedLayout->addWidget(recentIntervalSlider);
    recentlyAddedBox->setLayout(recentlyAddedLayout);

    connect(recentIntervalSlider, &QAbstractSlider::valueChanged, this, &OptionsDialog::numDaysToConsiderRecentChanged);

    auto thirdPartyReaderBox = new QGroupBox(tr("Third party reader"));
    thirdPartyReaderEdit = new QLineEdit();
    thirdPartyReaderEdit->setPlaceholderText(tr("Write {comic_file_path} where the path should go in the command"));
    auto clearButton = new QPushButton(tr("Clear"));
    auto thirdPartyReaderLayout = new QHBoxLayout();
    thirdPartyReaderLayout->addWidget(thirdPartyReaderEdit, 1);
    thirdPartyReaderLayout->addWidget(clearButton);
    thirdPartyReaderBox->setLayout(thirdPartyReaderLayout);
    connect(clearButton, &QPushButton::clicked, thirdPartyReaderEdit, &QLineEdit::clear);

    // Search history (fork-only): the master switch, the cap and a way to empty it.
    auto searchHistoryBox = new QGroupBox(tr("Search history"));
    searchHistoryCheck = new QCheckBox(tr("Keep the search history"));
    auto searchHistoryHint = new QLabel(tr("Show it when the search box is empty; turning this off restores the plain search menu."));
    searchHistoryHint->setWordWrap(true);
    searchHistoryMaxSpin = new QSpinBox();
    searchHistoryMaxSpin->setRange(SearchHistory::MinMaxItems, SearchHistory::MaxMaxItems);
    clearSearchHistoryButton = new QPushButton(tr("Clear history"));

    auto searchHistoryMaxLayout = new QHBoxLayout();
    searchHistoryMaxLayout->addWidget(new QLabel(tr("Keep at most")));
    searchHistoryMaxLayout->addWidget(searchHistoryMaxSpin);
    searchHistoryMaxLayout->addWidget(new QLabel(tr("searches")));
    searchHistoryMaxLayout->addStretch();

    auto searchHistoryLayout = new QVBoxLayout();
    searchHistoryLayout->addWidget(searchHistoryCheck);
    searchHistoryLayout->addWidget(searchHistoryHint);
    searchHistoryLayout->addLayout(searchHistoryMaxLayout);
    searchHistoryLayout->addWidget(clearSearchHistoryButton);
    searchHistoryBox->setLayout(searchHistoryLayout);

    connect(searchHistoryCheck, &QCheckBox::clicked, this, [this](bool checked) {
        SearchHistory::Store store(settings);
        store.setEnabled(checked);
        searchHistoryMaxSpin->setEnabled(checked);
        clearSearchHistoryButton->setEnabled(checked);
        emit optionsChanged();
    });
    connect(searchHistoryMaxSpin, &QSpinBox::valueChanged, this, [this](int value) {
        SearchHistory::Store store(settings);
        store.setMaxItems(value);
        emit optionsChanged();
    });
    connect(clearSearchHistoryButton, &QPushButton::clicked, this, [this] {
        SearchHistory::Store store(settings);
        store.clear();
        emit optionsChanged();
    });

    auto generalLayout = new QVBoxLayout();
    generalLayout->addWidget(languageBox);
    generalLayout->addWidget(trayIconBox);
    generalLayout->addWidget(apiKeyBox);
    generalLayout->addWidget(comicInfoXMLBox);
    generalLayout->addWidget(recentlyAddedBox);
    generalLayout->addWidget(thirdPartyReaderBox);
    generalLayout->addWidget(searchHistoryBox);
    generalLayout->addStretch();

    auto generalW = new QWidget;
    generalW->setLayout(generalLayout);

    return generalW;
}

QWidget *OptionsDialog::createLibrariesTab()
{
    updateLibrariesAtStartupCheck = new QCheckBox(tr("Update libraries at startup"));
    connect(updateLibrariesAtStartupCheck, &QCheckBox::clicked, this,
            [=, this](bool checked) {
                settings->setValue(UPDATE_LIBRARIES_AT_STARTUP, checked);
            });
    detectChangesAutomaticallyCheck = new QCheckBox(tr("Try to detect changes automatically"));
    connect(detectChangesAutomaticallyCheck, &QCheckBox::clicked, this,
            [=, this](bool checked) {
                settings->setValue(DETECT_CHANGES_IN_LIBRARIES_AUTOMATICALLY, checked);
            });
    updateLibrariesPeriodicallyCheck = new QCheckBox(tr("Update libraries periodically"));
    connect(updateLibrariesPeriodicallyCheck, &QCheckBox::clicked, this,
            [=, this](bool checked) {
                settings->setValue(UPDATE_LIBRARIES_PERIODICALLY, checked);
            });

    auto intervalLabel = new QLabel(tr("Interval:"));
    intervalComboBox = new QComboBox;
    intervalComboBox->addItem(tr("30 minutes"), static_cast<typename std::underlying_type<YACReader::LibrariesUpdateInterval>::type>(LibrariesUpdateInterval::Minutes30));
    intervalComboBox->addItem(tr("1 hour"), static_cast<typename std::underlying_type<YACReader::LibrariesUpdateInterval>::type>(LibrariesUpdateInterval::Hourly));
    intervalComboBox->addItem(tr("2 hours"), static_cast<typename std::underlying_type<YACReader::LibrariesUpdateInterval>::type>(LibrariesUpdateInterval::Hours2));
    intervalComboBox->addItem(tr("4 hours"), static_cast<typename std::underlying_type<YACReader::LibrariesUpdateInterval>::type>(LibrariesUpdateInterval::Hours4));
    intervalComboBox->addItem(tr("8 hours"), static_cast<typename std::underlying_type<YACReader::LibrariesUpdateInterval>::type>(LibrariesUpdateInterval::Hours8));
    intervalComboBox->addItem(tr("12 hours"), static_cast<typename std::underlying_type<YACReader::LibrariesUpdateInterval>::type>(LibrariesUpdateInterval::Hours12));
    intervalComboBox->addItem(tr("daily"), static_cast<typename std::underlying_type<YACReader::LibrariesUpdateInterval>::type>(LibrariesUpdateInterval::Daily));

    connect(intervalComboBox, QOverload<int>::of(&QComboBox::currentIndexChanged), this,
            [=, this](int index) {
                settings->setValue(UPDATE_LIBRARIES_PERIODICALLY_INTERVAL, index);
            });

    updateLibrariesAtCertainTimeCheck = new QCheckBox(tr("Update libraries at certain time"));
    connect(updateLibrariesAtCertainTimeCheck, &QCheckBox::clicked, this,
            [=, this](bool checked) {
                settings->setValue(UPDATE_LIBRARIES_AT_CERTAIN_TIME, checked);
            });

    auto timeLabel = new QLabel(tr("Time:"));
    updateLibrariesTimeEdit = new QTimeEdit;
    updateLibrariesTimeEdit->setDisplayFormat("hh:mm");
    connect(updateLibrariesTimeEdit, &QTimeEdit::timeChanged, this,
            [=, this](const QTime &time) {
                settings->setValue(UPDATE_LIBRARIES_AT_CERTAIN_TIME_TIME, time.toString("hh:mm"));
            });

    auto updateLibrariesPeriodicallyLayout = new QHBoxLayout;
    updateLibrariesPeriodicallyLayout->addWidget(intervalLabel);
    updateLibrariesPeriodicallyLayout->addWidget(intervalComboBox);
    updateLibrariesPeriodicallyLayout->addStretch();

    auto updateLibrariesAtCertainTimeLayout = new QHBoxLayout;
    updateLibrariesAtCertainTimeLayout->addWidget(timeLabel);
    updateLibrariesAtCertainTimeLayout->addWidget(updateLibrariesTimeEdit);
    updateLibrariesAtCertainTimeLayout->addStretch();

    auto librariesBoxLayout = new QVBoxLayout();
    librariesBoxLayout->addWidget(updateLibrariesAtStartupCheck);
    // TODO: try to use `QFileSystemWatcher`
    // librariesBoxLayout->addWidget(detectChangesAutomaticallyCheck);
    librariesBoxLayout->addWidget(updateLibrariesPeriodicallyCheck);
    librariesBoxLayout->addLayout(updateLibrariesPeriodicallyLayout);
    librariesBoxLayout->addWidget(updateLibrariesAtCertainTimeCheck);
    librariesBoxLayout->addLayout(updateLibrariesAtCertainTimeLayout);

    // Without word wrapping this label is the widest widget in the whole dialog, and because
    // QStackedWidget hints at the width of its widest page it would size every other section too.
    auto updatesWarningLabel = new QLabel(tr("WARNING! During library updates, writes to the database are disabled!\n"
                                             "Don't schedule updates while you may be actively using the app.\n"
                                             "During automatic updates, the app will block some of the actions until the update is finished.\n"
                                             "To stop an automatic update, tap on the loading indicator next to the Libraries title."));
    updatesWarningLabel->setWordWrap(true);
    librariesBoxLayout->addWidget(updatesWarningLabel);

    auto librariesBox = new QGroupBox(tr("Libraries"));
    librariesBox->setLayout(librariesBoxLayout);

    auto libraryModificationsBox = new QGroupBox(tr("Modifications detection"));

    compareModifiedDateWhenUpdatingLibrariesCheck = new QCheckBox(tr("Compare the modified date of files when updating a library (not recommended)"));
    connect(compareModifiedDateWhenUpdatingLibrariesCheck, &QCheckBox::clicked, this,
            [=, this](bool checked) {
                settings->setValue(COMPARE_MODIFIED_DATE_ON_LIBRARY_UPDATES, checked);
            });

    auto libraryUpdatesBoxLayout = new QVBoxLayout();
    libraryUpdatesBoxLayout->addWidget(compareModifiedDateWhenUpdatingLibrariesCheck);
    libraryModificationsBox->setLayout(libraryUpdatesBoxLayout);

    // paging: the all-libraries list and the reading history page the same way, so one
    // setting holds the size of both pages
    pageSizeSpin = new QSpinBox(this);
    pageSizeSpin->setRange(PageSizeMin, PageSizeMax);
    pageSizeSpin->setSingleStep(50);
    connect(pageSizeSpin, QOverload<int>::of(&QSpinBox::valueChanged), this, [this](int value) {
        settings->setValue(LIBRARY_PAGE_SIZE, value);
        emit optionsChanged();
    });

    auto pageSizeLayout = new QHBoxLayout();
    pageSizeLayout->addWidget(new QLabel(tr("Comics per page:")));
    pageSizeLayout->addWidget(pageSizeSpin);
    pageSizeLayout->addStretch();

    // history: the list is capped, so it stays a history and not the whole library
    historyMaxPagesSpin = new QSpinBox(this);
    historyMaxPagesSpin->setRange(HistoryMaxPagesMin, HistoryMaxPagesMax);
    connect(historyMaxPagesSpin, QOverload<int>::of(&QSpinBox::valueChanged), this, [this](int value) {
        settings->setValue(HISTORY_MAX_PAGES, value);
        emit optionsChanged();
    });

    auto historyMaxPagesLayout = new QHBoxLayout();
    historyMaxPagesLayout->addWidget(new QLabel(tr("History pages at most:")));
    historyMaxPagesLayout->addWidget(historyMaxPagesSpin);
    historyMaxPagesLayout->addStretch();

    auto pagingBoxLayout = new QVBoxLayout();
    pagingBoxLayout->addLayout(pageSizeLayout);
    pagingBoxLayout->addLayout(historyMaxPagesLayout);

    auto pagingBox = new QGroupBox(tr("Paged lists"));
    pagingBox->setLayout(pagingBoxLayout);

    unifiedModeOnStartupCheck = new QCheckBox(tr("Open \"All libraries\" at startup"));
    connect(unifiedModeOnStartupCheck, &QCheckBox::clicked, this, [this](bool checked) {
        settings->setValue(UNIFIED_MODE_ON_STARTUP, checked);
    });

    auto unifiedBoxLayout = new QVBoxLayout();
    unifiedBoxLayout->addWidget(unifiedModeOnStartupCheck);

    auto unifiedBox = new QGroupBox(tr("All libraries"));
    unifiedBox->setLayout(unifiedBoxLayout);

    auto deleteBoxLayout = new QVBoxLayout();

    deleteToTrashRadio = new QRadioButton(tr("Move to Trash (recommended)"));
    deleteRecycleBinRadio = new QRadioButton(tr("Move to the recycle bin"));
    deleteBoxLayout->addWidget(deleteToTrashRadio);
    deleteBoxLayout->addWidget(deleteRecycleBinRadio);

    manageTrashButton = new QPushButton(tr("Manage trash…"));
    connect(manageTrashButton, &QPushButton::clicked, this, &OptionsDialog::manageTrashRequested);

    auto manageLayout = new QHBoxLayout();
    manageLayout->addWidget(manageTrashButton);
    manageLayout->addStretch();
    deleteBoxLayout->addLayout(manageLayout);

    auto explanationToggle = new QToolButton;
    explanationToggle->setCheckable(true);
    explanationToggle->setChecked(false);
    explanationToggle->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    explanationToggle->setArrowType(Qt::RightArrow);
    explanationToggle->setText(tr("Why a Trash folder?"));
    explanationToggle->setAutoRaise(true);

    auto explanation = new QLabel(tr("The recycle bin keeps the file outside the library and gives no easy way back. "
                                     "The Trash keeps deleted comics inside their library: they stay readable, can be restored, "
                                     "and are only erased when you delete them permanently. Comics moved to the recycle bin do not appear in the Trash."));
    explanation->setWordWrap(true);
    explanation->setVisible(false);
    connect(explanationToggle, &QToolButton::toggled, this, [explanationToggle, explanation](bool checked) {
        explanation->setVisible(checked);
        explanationToggle->setArrowType(checked ? Qt::DownArrow : Qt::RightArrow);
    });

    deleteBoxLayout->addWidget(explanationToggle);
    deleteBoxLayout->addWidget(explanation);

    auto deleteBox = new QGroupBox(tr("Deleting comics"));
    deleteBox->setLayout(deleteBoxLayout);

    auto layout = new QVBoxLayout();
    layout->addWidget(pagingBox);
    layout->addWidget(unifiedBox);
    layout->addWidget(deleteBox);
    layout->addWidget(librariesBox);
    layout->addWidget(libraryModificationsBox);
    layout->addStretch();

    auto librariesW = new QWidget;
    librariesW->setLayout(layout);

    return librariesW;
}

QWidget *OptionsDialog::createFlowTab()
{
    auto switchFlowType = new QHBoxLayout();
    switchFlowType->addStretch();

    auto flowLayout = new QVBoxLayout;
    flowLayout->addWidget(gl);
    flowLayout->addLayout(switchFlowType);

    auto comicFlowW = new QWidget;
    comicFlowW->setLayout(flowLayout);

    return comicFlowW;
}

QWidget *OptionsDialog::createGridTab()
{
    // grid view background config
    useBackgroundImageCheck = new QCheckBox(tr("Enable background image"));

    opacityLabel = new QLabel(tr("Opacity level"));

    backgroundImageOpacitySlider = new QSlider(Qt::Horizontal);
    backgroundImageOpacitySlider->setRange(5, 100);

    blurLabel = new QLabel(tr("Blur level"));

    backgroundImageBlurRadiusSlider = new QSlider(Qt::Horizontal);
    backgroundImageBlurRadiusSlider->setRange(0, 100);

    useCurrentComicCoverCheck = new QCheckBox(tr("Use selected comic cover as background"));

    resetButton = new QPushButton(tr("Restore defaults"));

    auto gridBackgroundLayout = new QVBoxLayout();
    gridBackgroundLayout->addWidget(useBackgroundImageCheck);
    gridBackgroundLayout->addWidget(opacityLabel);
    gridBackgroundLayout->addWidget(backgroundImageOpacitySlider);
    gridBackgroundLayout->addWidget(blurLabel);
    gridBackgroundLayout->addWidget(backgroundImageBlurRadiusSlider);
    gridBackgroundLayout->addWidget(useCurrentComicCoverCheck);
    gridBackgroundLayout->addWidget(resetButton, 0, Qt::AlignRight);

    auto gridBackgroundGroup = new QGroupBox(tr("Background"));
    gridBackgroundGroup->setLayout(gridBackgroundLayout);

    displayGlobalContinueReadingBannerCheck = new QCheckBox(tr("Display continue reading banner"));
    displayContinueReadingBannerCheck = new QCheckBox(tr("Display current comic banner"));

    auto continueReadingLayout = new QVBoxLayout();
    continueReadingLayout->addWidget(displayGlobalContinueReadingBannerCheck);
    continueReadingLayout->addWidget(displayContinueReadingBannerCheck);

    auto continueReadingGroup = new QGroupBox(tr("Continue reading"));
    continueReadingGroup->setLayout(continueReadingLayout);

    mixFoldersAndComicsCheck = new QCheckBox(tr("Mix folders and comics"));
    startComicsOnNewRowCheck = new QCheckBox(tr("Start comics on a new row"));

    auto gridContentLayout = new QVBoxLayout();
    gridContentLayout->addWidget(mixFoldersAndComicsCheck);
    gridContentLayout->addWidget(startComicsOnNewRowCheck);

    auto gridContentGroup = new QGroupBox(tr("Content"));
    gridContentGroup->setLayout(gridContentLayout);

    connect(useBackgroundImageCheck, &QAbstractButton::clicked, this, &OptionsDialog::useBackgroundImageCheckClicked);
    connect(backgroundImageOpacitySlider, &QAbstractSlider::valueChanged, this, &OptionsDialog::backgroundImageOpacitySliderChanged);
    connect(backgroundImageBlurRadiusSlider, &QAbstractSlider::valueChanged, this, &OptionsDialog::backgroundImageBlurRadiusSliderChanged);
    connect(useCurrentComicCoverCheck, &QCheckBox::clicked, this, &OptionsDialog::useCurrentComicCoverCheckClicked);
    connect(resetButton, &QPushButton::clicked, this, &OptionsDialog::resetToDefaults);
    // end grid view background config

    connect(displayGlobalContinueReadingBannerCheck, &QCheckBox::clicked, this, [this]() {
        this->settings->setValue(DISPLAY_GLOBAL_CONTINUE_READING_IN_GRID_VIEW, this->displayGlobalContinueReadingBannerCheck->isChecked());

        emit optionsChanged();
    });

    connect(displayContinueReadingBannerCheck, &QCheckBox::clicked, this, [this]() {
        this->settings->setValue(DISPLAY_CONTINUE_READING_IN_GRID_VIEW, this->displayContinueReadingBannerCheck->isChecked());

        emit optionsChanged();
    });

    connect(mixFoldersAndComicsCheck, &QCheckBox::clicked, this, [this](bool checked) {
        settings->setValue(COMICS_GRID_MIX_FOLDERS_AND_COMICS, checked);
        startComicsOnNewRowCheck->setEnabled(checked);
        emit optionsChanged();
    });

    connect(startComicsOnNewRowCheck, &QCheckBox::clicked, this, [this](bool checked) {
        settings->setValue(COMICS_GRID_START_COMICS_ON_NEW_ROW, checked);
        emit optionsChanged();
    });

    auto gridViewLayout = new QVBoxLayout();
    gridViewLayout->addWidget(gridBackgroundGroup);
    gridViewLayout->addWidget(gridContentGroup);
    gridViewLayout->addWidget(continueReadingGroup);
    gridViewLayout->addStretch();

    auto gridViewW = new QWidget;
    gridViewW->setLayout(gridViewLayout);

    return gridViewW;
}

QWidget *OptionsDialog::createAppearanceTab()
{
    return new AppearanceTabWidget(
            ThemeManager::instance().getAppearanceConfiguration(),
            ThemeManager::instance().getRepository(),
            []() { return ThemeManager::instance().getCurrentTheme().sourceJson; },
            [](const QJsonObject &json) { ThemeManager::instance().setTheme(makeTheme(json)); },
            this);
}

#include "options_dialog.h"

#include "api_key_dialog.h"
#include "app_language_utils.h"
#include "appearance_tab_widget.h"
#include "ocr/ocr_capture_settings.h"
#include "ocr/ocr_model_manager_dialog.h"
#include "ocr/ocr_models.h"
#include "overlap_slider.h"
#include "search_history/search_history_store.h"
#include "theme_factory.h"
#include "theme_manager.h"
#include "update_check_ui.h"
#include "update_checker.h"
#include "webtoon_cache_storage.h"
#include "wheel_guard.h"
#include "yacreader_3d_flow_config_widget.h"
#include "yacreader_global_gui.h"
#include "yacreader_settings_widget.h"

#include <QAbstractSlider>
#include <QApplication>
#include <QDesktopServices>
#include <QDir>
#include <QFileDialog>
#include <QFileInfo>
#include <QFontInfo>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QLayout>
#include <QMessageBox>
#include <QScrollArea>
#include <QSettings>
#include <QShowEvent>
#include <QToolButton>
#include <QUrl>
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
    auto ocrW = createOcrTab();
    auto readerW = createReaderTab();

    auto appearanceW = createAppearanceTab();

    auto settingsWidget = new YACReaderSettingsWidget();
    settingsWidget->addPage(generalW, tr("General"));
    settingsWidget->addPage(librariesW, tr("Libraries"));
    settingsWidget->addPage(comicFlowW, tr("Comic Flow"));
    settingsWidget->addPage(gridViewW, tr("Grid view"));
    settingsWidget->addPage(ocrW, tr("OCR"));
    settingsWidget->addPage(readerW, tr("Reader"));
    settingsWidget->addPage(appearanceW, tr("Appearance"));
    settingsWidget->addPage(shortcutsPage, shortcutsPage->windowTitle());

    auto *wheelGuard = new WheelGuard(settingsWidget);
    wheelGuard->watch(settingsWidget);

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
    setObjectName(QStringLiteral("libraryOptionsDialog"));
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

    loadOcrSettings();
    loadReaderSettings();
    updateOptions->setAutomaticCheckEnabled(YACReader::AppUpdate::readUpdatePreferences().autoCheck);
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
    saveOcrSettings();
    saveReaderSettings();
    settings->sync();

    YACReader::DeletePreferences deletePreferences;
    deletePreferences.policy = deleteRecycleBinRadio->isChecked() ? YACReader::DeletePolicy::RecycleBin : YACReader::DeletePolicy::Trash;
    YACReader::saveDeletePreferences(deletePreferences);

    // a normal Save writes the language too, so the hint has to follow the new value
    updateRestartHint();

    {
        auto updatePreferences = YACReader::AppUpdate::readUpdatePreferences();
        updatePreferences.autoCheck = updateOptions->automaticCheckEnabled();
        YACReader::AppUpdate::saveUpdatePreferences(updatePreferences);
    }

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

    updateOptions = new UpdateOptionsGroup(this);
    auto generalLayout = new QVBoxLayout();
    generalLayout->addWidget(languageBox);
    generalLayout->addWidget(trayIconBox);
    generalLayout->addWidget(apiKeyBox);
    generalLayout->addWidget(comicInfoXMLBox);
    generalLayout->addWidget(recentlyAddedBox);
    generalLayout->addWidget(thirdPartyReaderBox);
    generalLayout->addWidget(searchHistoryBox);
    generalLayout->addWidget(updateOptions);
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

namespace {
int defaultOcrTextFontSize()
{
    const QFontInfo info(QApplication::font());
    const int size = info.pointSize();
    return qBound(YACReader::OcrCapture::MinTextFontSize,
                  size > 0 ? size : 10,
                  YACReader::OcrCapture::MaxTextFontSize);
}
} // namespace

QWidget *OptionsDialog::createOcrTab()
{
    auto *page = new QWidget;
    auto *layout = new QVBoxLayout(page);

    auto *folderBox = new QGroupBox(tr("Capture folder"), page);
    auto *folderLayout = new QVBoxLayout(folderBox);
    auto *folderHint = new QLabel(tr("Capture images are written to this folder. Leave it empty to use each library's "
                                     "hidden capture folder; a folder set here is shared by every library."),
                                  folderBox);
    folderHint->setWordWrap(true);
    folderLayout->addWidget(folderHint);

    auto *folderRow = new QHBoxLayout();
    ocrOutputEdit = new QLineEdit(folderBox);
    ocrOutputEdit->setObjectName(QStringLiteral("ocrOutputEdit"));
    ocrOutputEdit->setPlaceholderText(tr("Default: the library's hidden capture folder, or Pictures/YACReader OCR outside a library"));
    ocrOutputEdit->setToolTip(tr("Folder where the PNG captures are written"));
    folderRow->addWidget(ocrOutputEdit, 1);

    ocrBrowseOutputButton = new QPushButton(QStringLiteral("..."), folderBox);
    ocrBrowseOutputButton->setObjectName(QStringLiteral("ocrBrowseOutputDirectory"));
    ocrBrowseOutputButton->setToolTip(tr("Choose the capture folder"));
    connect(ocrBrowseOutputButton, &QPushButton::clicked, this, &OptionsDialog::browseOcrOutputDirectory);
    folderRow->addWidget(ocrBrowseOutputButton);

    ocrOpenOutputButton = new QPushButton(tr("Open folder"), folderBox);
    ocrOpenOutputButton->setObjectName(QStringLiteral("ocrOpenOutputDirectory"));
    ocrOpenOutputButton->setToolTip(tr("Open the folder where captures are saved"));
    connect(ocrOpenOutputButton, &QPushButton::clicked, this, &OptionsDialog::openOcrOutputDirectory);
    folderRow->addWidget(ocrOpenOutputButton);

    ocrResetOutputButton = new QPushButton(tr("Use default"), folderBox);
    ocrResetOutputButton->setObjectName(QStringLiteral("ocrResetOutputDirectory"));
    ocrResetOutputButton->setToolTip(tr("Clear the folder so each library uses its own hidden capture folder"));
    connect(ocrResetOutputButton, &QPushButton::clicked, this, &OptionsDialog::clearOcrOutputDirectory);
    folderRow->addWidget(ocrResetOutputButton);
    folderLayout->addLayout(folderRow);

    ocrDefaultDirectoryLabel = new QLabel(folderBox);
    ocrDefaultDirectoryLabel->setObjectName(QStringLiteral("ocrDefaultDirectoryLabel"));
    ocrDefaultDirectoryLabel->setWordWrap(true);
    folderLayout->addWidget(ocrDefaultDirectoryLabel);
    connect(ocrOutputEdit, &QLineEdit::textChanged, this, [this] { updateOcrDirectoryState(); });
    layout->addWidget(folderBox);

    auto *nameBox = new QGroupBox(tr("File name"), page);
    auto *nameLayout = new QVBoxLayout(nameBox);

    auto *templateRow = new QHBoxLayout();
    templateRow->addWidget(new QLabel(tr("Template"), nameBox));
    ocrTemplateEdit = new QLineEdit(nameBox);
    ocrTemplateEdit->setObjectName(QStringLiteral("ocrTemplateEdit"));
    ocrTemplateEdit->setPlaceholderText(QStringLiteral("{comic}_p{page}_{text}.png"));
    ocrTemplateEdit->setToolTip(tr("Tags: {comic} {page} {text} {series} {title} and other metadata; "
                                   "[optional] segments disappear when empty."));
    templateRow->addWidget(ocrTemplateEdit, 1);
    nameLayout->addLayout(templateRow);

    auto *conflictRow = new QHBoxLayout();
    conflictRow->addWidget(new QLabel(tr("When the file exists"), nameBox));
    ocrConflictCombo = new QComboBox(nameBox);
    ocrConflictCombo->setObjectName(QStringLiteral("ocrConflictCombo"));
    ocrConflictCombo->addItem(tr("Rename"), QStringLiteral("rename"));
    ocrConflictCombo->addItem(tr("Overwrite"), QStringLiteral("overwrite"));
    ocrConflictCombo->addItem(tr("Cancel"), QStringLiteral("cancel"));
    ocrConflictCombo->setToolTip(tr("What to do when the file already exists"));
    conflictRow->addWidget(ocrConflictCombo, 1);
    nameLayout->addLayout(conflictRow);

    auto *conversionRow = new QHBoxLayout();
    conversionRow->addWidget(new QLabel(tr("Auto conversion"), nameBox));
    ocrConversionCombo = new QComboBox(nameBox);
    ocrConversionCombo->setObjectName(QStringLiteral("ocrConversionCombo"));
    ocrConversionCombo->addItem(tr("Off"), QStringLiteral("off"));
    ocrConversionCombo->addItem(tr("Simplified Chinese"), QStringLiteral("simplified"));
    ocrConversionCombo->addItem(tr("Traditional Chinese"), QStringLiteral("traditional"));
    ocrConversionCombo->setToolTip(tr("Runs after every recognition. Japanese and English text is left alone."));
    conversionRow->addWidget(ocrConversionCombo, 1);
    nameLayout->addLayout(conversionRow);
    layout->addWidget(nameBox);

    auto *savingBox = new QGroupBox(tr("Saving and text"), page);
    auto *savingLayout = new QVBoxLayout(savingBox);

    auto *fontRow = new QHBoxLayout();
    fontRow->addWidget(new QLabel(tr("Recognized text size"), savingBox));
    ocrTextFontSizeSpin = new QSpinBox(savingBox);
    ocrTextFontSizeSpin->setObjectName(QStringLiteral("ocrTextFontSize"));
    ocrTextFontSizeSpin->setRange(YACReader::OcrCapture::MinTextFontSize,
                                  YACReader::OcrCapture::MaxTextFontSize);
    ocrTextFontSizeSpin->setSuffix(tr(" pt"));
    ocrTextFontSizeSpin->setToolTip(tr("Point size of the recognized text and file name preview"));
    fontRow->addWidget(ocrTextFontSizeSpin);
    fontRow->addStretch();
    savingLayout->addLayout(fontRow);

    ocrExitAfterSaveCheck = new QCheckBox(tr("Leave capture mode after saving"), savingBox);
    ocrExitAfterSaveCheck->setObjectName(QStringLiteral("ocrExitAfterSave"));
    ocrExitAfterSaveCheck->setToolTip(tr("A written capture closes the workspace instead of showing the file card"));
    savingLayout->addWidget(ocrExitAfterSaveCheck);

    ocrBalanceFileNameCheck = new QCheckBox(tr("Fit long file names automatically"), savingBox);
    ocrBalanceFileNameCheck->setObjectName(QStringLiteral("ocrBalanceFileName"));
    ocrBalanceFileNameCheck->setToolTip(tr("When the full path is too long, shorten the comic name in the middle so the "
                                           "recognized text stays; a name that fits is left alone"));
    savingLayout->addWidget(ocrBalanceFileNameCheck);

    auto *limitRow = new QHBoxLayout();
    limitRow->addWidget(new QLabel(tr("Path limit"), savingBox));
    ocrPathLengthSpin = new QSpinBox(savingBox);
    ocrPathLengthSpin->setObjectName(QStringLiteral("ocrPathLimit"));
    ocrPathLengthSpin->setRange(YACReader::OcrCapture::MinPathLength,
                                YACReader::OcrCapture::MaxPathLength);
    ocrPathLengthSpin->setValue(YACReader::OcrCapture::DefaultPathLength);
    ocrPathLengthSpin->setKeyboardTracking(false);
    ocrPathLengthSpin->setToolTip(tr("Maximum length of the full saved path in characters; a name over it is shortened "
                                     "when fitting is on, or refused when it is off"));
    limitRow->addWidget(ocrPathLengthSpin);
    limitRow->addStretch();
    savingLayout->addLayout(limitRow);
    layout->addWidget(savingBox);

    auto *noteBox = new QGroupBox(tr("Dialogue note"), page);
    auto *noteLayout = new QVBoxLayout(noteBox);
    ocrNoteOnRotatedPageCheck = new QCheckBox(tr("Note on a turned page"), noteBox);
    ocrNoteOnRotatedPageCheck->setObjectName(QStringLiteral("ocrNoteOnRotate"));
    ocrNoteOnRotatedPageCheck->setToolTip(tr("Recognise the dialogue of a page you turned and show it above the page"));
    noteLayout->addWidget(ocrNoteOnRotatedPageCheck);
    auto *noteHint = new QLabel(tr("The View menu has the same switch while a comic is open."), noteBox);
    noteHint->setWordWrap(true);
    noteLayout->addWidget(noteHint);
    layout->addWidget(noteBox);

    auto *modelsBox = new QGroupBox(tr("OCR models"), page);
    auto *modelsLayout = new QHBoxLayout(modelsBox);
    auto *modelsHint = new QLabel(tr("Download, import, replace or delete the models used by Capture image (OCR)."),
                                  modelsBox);
    modelsHint->setWordWrap(true);
    modelsLayout->addWidget(modelsHint, 1);
    ocrModelsButton = new QPushButton(tr("OCR models..."), modelsBox);
    ocrModelsButton->setObjectName(QStringLiteral("ocrModelsButton"));
    connect(ocrModelsButton, &QPushButton::clicked, this, &OptionsDialog::openOcrModels);
    modelsLayout->addWidget(ocrModelsButton, 0, Qt::AlignRight);
    layout->addWidget(modelsBox);

    layout->addStretch();
    return page;
}

QWidget *OptionsDialog::createReaderTab()
{
    auto *scroll = new QScrollArea;
    scroll->setObjectName(QStringLiteral("readerPageScrollArea"));
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);
    scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    auto *page = new QWidget;
    auto *layout = new QVBoxLayout(page);

    // Random comic: weighted by reading state by default; uniform ignores the
    // weights. Both the reader and the library edit the shared common settings.
    auto *randomBox = new QGroupBox(tr("Random comic"), page);
    auto *randomLayout = new QVBoxLayout(randomBox);
    auto *randomModeRow = new QHBoxLayout();
    randomModeRow->addWidget(new QLabel(tr("Pick by")));
    randomComicModeCombo = new QComboBox(page);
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
                                     "weight is 0, the random pick is uniform."),
                                  randomBox);
    randomHint->setWordWrap(true);
    randomLayout->addWidget(randomHint);

    randomRecentCheckBox = new QCheckBox(tr("Favour recently updated comics"), randomBox);
    randomRecentCheckBox->setObjectName(QStringLiteral("randomRecentCheckBox"));
    randomRecentCheckBox->setChecked(defaults.recentUpdateEnabled);
    randomRecentCheckBox->setToolTip(tr("Comics whose stored update time is inside the window get the multiplier below"));
    randomLayout->addWidget(randomRecentCheckBox);

    auto *recentDaysRow = new QHBoxLayout();
    recentDaysRow->addWidget(new QLabel(tr("Recently updated within")));
    randomRecentDaysSpinBox = new QSpinBox(randomBox);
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
    randomHistoryLimitSpinBox = new QSpinBox(randomBox);
    randomHistoryLimitSpinBox->setObjectName(QStringLiteral("randomHistoryLimitSpinBox"));
    randomHistoryLimitSpinBox->setRange(0, 100000);
    randomHistoryLimitSpinBox->setSingleStep(100);
    randomHistoryLimitSpinBox->setValue(defaults.historyLimit);
    randomHistoryLimitSpinBox->setToolTip(tr("How many recent random picks are remembered for the reduced weight; 0 turns the history off"));
    historyLimitRow->addWidget(randomHistoryLimitSpinBox, 1);
    randomLayout->addLayout(historyLimitRow);

    auto *historyMinRow = new QHBoxLayout();
    historyMinRow->addWidget(new QLabel(tr("Random history minimum multiplier")));
    randomHistoryMinMultiplierSpinBox = new QDoubleSpinBox(randomBox);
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
                                            "history size of 0 turns it off."),
                                         randomBox);
    randomHistoryHint->setWordWrap(true);
    randomLayout->addWidget(randomHistoryHint);

    randomRestoreRecommendedButton = new QPushButton(tr("Restore the recommended values"), randomBox);
    randomRestoreRecommendedButton->setObjectName(QStringLiteral("randomRestoreRecommendedButton"));
    connect(randomRestoreRecommendedButton, &QPushButton::clicked, this, [this, defaults] {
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
    randomLayout->addWidget(randomRestoreRecommendedButton);

    connect(randomComicModeCombo, qOverload<int>(&QComboBox::currentIndexChanged), this, [this](int) {
        updateRandomComicWeightFields();
    });
    connect(randomRecentCheckBox, &QCheckBox::toggled, this, [this](bool) {
        updateRandomComicWeightFields();
    });
    layout->addWidget(randomBox);

    auto *imageBox = new QGroupBox(tr("Image options"), page);
    auto *imageLayout = new QVBoxLayout(imageBox);

    readerEnlargeImagesCheckBox = new QCheckBox(tr("Enlarge images to fit width/height"), imageBox);
    readerEnlargeImagesCheckBox->setObjectName(QStringLiteral("readerEnlargeImagesCheckBox"));
    imageLayout->addWidget(readerEnlargeImagesCheckBox);

    readerCoverSinglePageCheckBox = new QCheckBox(tr("Show covers as single page"), imageBox);
    readerCoverSinglePageCheckBox->setObjectName(QStringLiteral("readerCoverSinglePageCheckBox"));
    imageLayout->addWidget(readerCoverSinglePageCheckBox);

    readerDoublePageShadowCheckBox = new QCheckBox(tr("Show book fold shadow"), imageBox);
    readerDoublePageShadowCheckBox->setObjectName(QStringLiteral("readerDoublePageShadowCheckBox"));
    imageLayout->addWidget(readerDoublePageShadowCheckBox);

    auto *scalingRow = new QHBoxLayout();
    scalingRow->addWidget(new QLabel(tr("Scaling method"), imageBox));
    readerScalingMethodCombo = new QComboBox(imageBox);
    readerScalingMethodCombo->setObjectName(QStringLiteral("readerScalingMethodCombo"));
    readerScalingMethodCombo->addItem(tr("Nearest (fast, low quality)"));
    readerScalingMethodCombo->addItem(tr("Bilinear"));
    readerScalingMethodCombo->addItem(tr("Lanczos (better quality)"));
    readerScalingMethodCombo->addItem(tr("Bicubic"));
    scalingRow->addWidget(readerScalingMethodCombo, 1);
    imageLayout->addLayout(scalingRow);
    layout->addWidget(imageBox);

    // spread-join: the same four settings as the reader's Options dialog, in
    // the reader's own YACReader.ini. The cross-page panel's shortcut hint and
    // the reference scan timings belong to the reader and are not repeated here.
    auto *spreadBox = new QGroupBox(tr("Automatic joining"), page);
    auto *spreadBoxLayout = new QVBoxLayout(spreadBox);

    spreadJoinCheckBox = new QCheckBox(tr("Join page manga spreads"), spreadBox);
    spreadJoinCheckBox->setObjectName(QStringLiteral("spreadJoinCheckBox"));
    spreadJoinCheckBox->setToolTip(tr("Show the two halves of a spread as one picture, in single and double page mode"));
    spreadBoxLayout->addWidget(spreadJoinCheckBox);

    spreadJoinContinuousCheckBox = new QCheckBox(tr("Join spreads in continuous scroll"), spreadBox);
    spreadJoinContinuousCheckBox->setObjectName(QStringLiteral("spreadJoinContinuousCheckBox"));
    spreadJoinContinuousCheckBox->setToolTip(tr("Show the two halves of a spread as one picture while scrolling"));
    spreadBoxLayout->addWidget(spreadJoinContinuousCheckBox);

    auto *sensitivityRow = new QHBoxLayout();
    sensitivityRow->addWidget(new QLabel(tr("Sensitivity"), spreadBox));
    spreadSensitivityCombo = new QComboBox(spreadBox);
    spreadSensitivityCombo->setObjectName(QStringLiteral("spreadSensitivityCombo"));
    spreadSensitivityCombo->addItem(tr("Strict"), 0);
    spreadSensitivityCombo->addItem(tr("Balanced"), 1);
    spreadSensitivityCombo->addItem(tr("Loose"), 2);
    spreadSensitivityCombo->setToolTip(tr("How eager the automatic joining is. Balanced is the default: Strict misses more spreads, Loose joins doubtful pages."));
    sensitivityRow->addWidget(spreadSensitivityCombo, 1);
    spreadBoxLayout->addLayout(sensitivityRow);

    auto *overlapRow = new QHBoxLayout();
    overlapRow->addWidget(new QLabel(tr("Largest overlap"), spreadBox));
    maxOverlapSlider = new OverlapSlider(spreadBox);
    maxOverlapSlider->setObjectName(QStringLiteral("maxOverlapSlider"));
    maxOverlapSlider->setRange(YACReader::ReaderSettings::MinSpreadOverlap, YACReader::ReaderSettings::MaxSpreadOverlap);
    maxOverlapSlider->setMinimumHeight(26);
    maxOverlapSlider->setTickValues({ 12, 20, 50 });
    maxOverlapSlider->setToolTip(tr("Largest strip the two files may share. Typical scans share 4–8%; 0 turns the overlap search off."));
    overlapRow->addWidget(maxOverlapSlider, 1);
    maxOverlapValue = new QLabel(spreadBox);
    maxOverlapValue->setObjectName(QStringLiteral("maxOverlapValue"));
    maxOverlapValue->setMinimumWidth(130);
    overlapRow->addWidget(maxOverlapValue);
    spreadBoxLayout->addLayout(overlapRow);

    connect(maxOverlapSlider, &QSlider::valueChanged, this, &OptionsDialog::updateOverlapLabel);

    auto *overlapHint = new QLabel(tr("Typical scanned pages overlap by 4–8%, and the default 12% already leaves room for that. "
                                      "Raising the limit makes every book scan slower, and a real spread almost never overlaps "
                                      "more than 20%. 50% is not recommended: only raise it for a book that is known to be missed."),
                                   spreadBox);
    overlapHint->setWordWrap(true);
    spreadBoxLayout->addWidget(overlapHint);
    layout->addWidget(spreadBox);

    // webtoon: the same processing options as the reader's Options dialog, in
    // the reader's own YACReader.ini. The page keeps the reader's wording and
    // ranges but only writes changed keys on Save.
    auto *webtoonBox = new QGroupBox(tr("Webtoon processing"), page);
    auto *webtoonLayout = new QVBoxLayout(webtoonBox);

    webtoonSlicingCheckBox = new QCheckBox(tr("Convert webtoons to pages"), webtoonBox);
    webtoonSlicingCheckBox->setObjectName(QStringLiteral("webtoonSlicingCheckBox"));
    webtoonSlicingCheckBox->setToolTip(tr("Read a long vertical strip as pages, one drawing at a time"));
    webtoonLayout->addWidget(webtoonSlicingCheckBox);

    webtoonAutoEnterCheckBox = new QCheckBox(tr("Open webtoons in processing mode"), webtoonBox);
    webtoonAutoEnterCheckBox->setObjectName(QStringLiteral("webtoonAutoEnterCheckBox"));
    webtoonAutoEnterCheckBox->setToolTip(tr("Show the cut lines and the source pages of a webtoon when it is opened"));
    webtoonLayout->addWidget(webtoonAutoEnterCheckBox);

    webtoonLayout->addWidget(new QLabel(tr("Ctrl+S in the manual cut"), webtoonBox));
    webtoonSaveStayRadioButton = new QRadioButton(tr("Save and stay"), webtoonBox);
    webtoonSaveStayRadioButton->setObjectName(QStringLiteral("webtoonSaveStayRadioButton"));
    webtoonSaveStayRadioButton->setToolTip(tr("Write the reader's lines and stay in the manual cut"));
    webtoonSaveExitRadioButton = new QRadioButton(tr("Save and exit"), webtoonBox);
    webtoonSaveExitRadioButton->setObjectName(QStringLiteral("webtoonSaveExitRadioButton"));
    webtoonSaveExitRadioButton->setToolTip(tr("Write the reader's lines and leave the manual cut"));
    auto *saveKeyRow = new QHBoxLayout();
    saveKeyRow->addWidget(webtoonSaveStayRadioButton);
    saveKeyRow->addWidget(webtoonSaveExitRadioButton);
    saveKeyRow->addStretch();
    webtoonLayout->addLayout(saveKeyRow);

    webtoonCutAskUnsavedCheckBox = new QCheckBox(tr("Ask before leaving the manual cut with unsaved changes"), webtoonBox);
    webtoonCutAskUnsavedCheckBox->setObjectName(QStringLiteral("webtoonCutAskUnsavedCheckBox"));
    webtoonCutAskUnsavedCheckBox->setToolTip(tr("Escape, the manual-cut switch and closing the reader ask whether to save, "
                                                "discard or stay when the manual cut has unsaved changes"));
    connect(webtoonCutAskUnsavedCheckBox, &QCheckBox::toggled, this, &OptionsDialog::updateWebtoonCutAskHint);
    webtoonLayout->addWidget(webtoonCutAskUnsavedCheckBox);
    webtoonCutAskHintLabel = new QLabel(webtoonBox);
    webtoonCutAskHintLabel->setObjectName(QStringLiteral("webtoonCutAskHintLabel"));
    webtoonCutAskHintLabel->setWordWrap(true);
    webtoonLayout->addWidget(webtoonCutAskHintLabel);

    auto *overhangRow = new QHBoxLayout();
    overhangRow->addWidget(new QLabel(tr("Cut line overhang"), webtoonBox));
    webtoonCutLineOverhangSpinBox = new QSpinBox(webtoonBox);
    webtoonCutLineOverhangSpinBox->setObjectName(QStringLiteral("webtoonCutLineOverhangSpinBox"));
    webtoonCutLineOverhangSpinBox->setRange(ReaderSettings::MinWebtoonCutLineOverhang,
                                            ReaderSettings::MaxWebtoonCutLineOverhang);
    webtoonCutLineOverhangSpinBox->setSuffix(tr(" px"));
    webtoonCutLineOverhangSpinBox->setToolTip(tr("How far the cut lines stick out of the page on each side"));
    overhangRow->addWidget(webtoonCutLineOverhangSpinBox, 1);
    webtoonLayout->addLayout(overhangRow);

    auto *pageAspectRow = new QHBoxLayout();
    pageAspectRow->addWidget(new QLabel(tr("Page aspect limit"), webtoonBox));
    webtoonPageAspectSpinBox = new QDoubleSpinBox(webtoonBox);
    webtoonPageAspectSpinBox->setObjectName(QStringLiteral("webtoonPageAspectSpinBox"));
    webtoonPageAspectSpinBox->setRange(ReaderSettings::MinWebtoonPageAspect, ReaderSettings::MaxWebtoonPageAspect);
    webtoonPageAspectSpinBox->setSingleStep(0.1);
    webtoonPageAspectSpinBox->setDecimals(1);
    webtoonPageAspectSpinBox->setToolTip(tr("A page taller than this many times its width is cut where the "
                                            "artwork allows it: at an empty band, at a paper gutter the second "
                                            "measurement finds (even when a balloon sits in it), or at the white "
                                            "between two pictures. It never cuts through a drawing or a line of "
                                            "text; a page with no such boundary stays as tall as it is. 0 turns "
                                            "the rule off."));
    pageAspectRow->addWidget(webtoonPageAspectSpinBox, 1);
    webtoonLayout->addLayout(pageAspectRow);

    auto *minPanelRow = new QHBoxLayout();
    minPanelRow->addWidget(new QLabel(tr("Smallest drawing"), webtoonBox));
    webtoonMinPanelAspectSpinBox = new QDoubleSpinBox(webtoonBox);
    webtoonMinPanelAspectSpinBox->setObjectName(QStringLiteral("webtoonMinPanelAspectSpinBox"));
    webtoonMinPanelAspectSpinBox->setRange(ReaderSettings::MinWebtoonMinDrawingAspect,
                                           ReaderSettings::MaxWebtoonMinDrawingAspect);
    webtoonMinPanelAspectSpinBox->setSingleStep(0.05);
    webtoonMinPanelAspectSpinBox->setDecimals(2);
    webtoonMinPanelAspectSpinBox->setToolTip(tr("A drawing flatter than this, without the empty bands around it, "
                                                "is folded into the page next to it instead of becoming a page "
                                                "of its own; so is a drawing much smaller than both drawings "
                                                "beside it. 0 turns the rule off."));
    minPanelRow->addWidget(webtoonMinPanelAspectSpinBox, 1);
    webtoonLayout->addLayout(minPanelRow);

    auto *bandDriftRow = new QHBoxLayout();
    bandDriftRow->addWidget(new QLabel(tr("Empty band drift"), webtoonBox));
    webtoonBandDriftSpinBox = new QSpinBox(webtoonBox);
    webtoonBandDriftSpinBox->setObjectName(QStringLiteral("webtoonBandDriftSpinBox"));
    webtoonBandDriftSpinBox->setRange(ReaderSettings::MinWebtoonBandDrift, ReaderSettings::MaxWebtoonBandDrift);
    webtoonBandDriftSpinBox->setSingleStep(2);
    webtoonBandDriftSpinBox->setToolTip(tr("How much the brightness of a band may change from one end to the "
                                           "other and still count as empty. A bigger value cuts more pages and a "
                                           "smaller one cuts fewer; 0 accepts only a perfectly even band."));
    bandDriftRow->addWidget(webtoonBandDriftSpinBox, 1);
    webtoonLayout->addLayout(bandDriftRow);

    auto *widthToleranceRow = new QHBoxLayout();
    widthToleranceRow->addWidget(new QLabel(tr("Page width tolerance"), webtoonBox));
    webtoonWidthToleranceSpinBox = new QSpinBox(webtoonBox);
    webtoonWidthToleranceSpinBox->setObjectName(QStringLiteral("webtoonWidthToleranceSpinBox"));
    webtoonWidthToleranceSpinBox->setRange(ReaderSettings::MinWebtoonWidthTolerance,
                                           ReaderSettings::MaxWebtoonWidthTolerance);
    webtoonWidthToleranceSpinBox->setSingleStep(1);
    webtoonWidthToleranceSpinBox->setSuffix(QStringLiteral(" %"));
    webtoonWidthToleranceSpinBox->setToolTip(tr("Two pages only join when their widths are this close. A gap "
                                                "would show as a step in the artwork."));
    widthToleranceRow->addWidget(webtoonWidthToleranceSpinBox, 1);
    webtoonLayout->addLayout(widthToleranceRow);

    auto *gapModeRow = new QHBoxLayout();
    gapModeRow->addWidget(new QLabel(tr("Empty bands"), webtoonBox));
    webtoonGapModeComboBox = new QComboBox(webtoonBox);
    webtoonGapModeComboBox->setObjectName(QStringLiteral("webtoonGapModeComboBox"));
    webtoonGapModeComboBox->addItem(tr("Compress the empty bands"), 0);
    webtoonGapModeComboBox->addItem(tr("Keep the empty bands (cut through the middle)"), 1);
    webtoonGapModeComboBox->setToolTip(tr("Compress drops the empty rows and keeps a small margin around each drawing. "
                                          "Keep shows the band and cuts through its middle, so each page keeps one half."));
    gapModeRow->addWidget(webtoonGapModeComboBox, 1);
    webtoonLayout->addLayout(gapModeRow);

    auto *marginModeRow = new QHBoxLayout();
    marginModeRow->addWidget(new QLabel(tr("Empty band margin"), webtoonBox));
    webtoonGapMarginModeComboBox = new QComboBox(webtoonBox);
    webtoonGapMarginModeComboBox->setObjectName(QStringLiteral("webtoonGapMarginModeComboBox"));
    webtoonGapMarginModeComboBox->addItem(tr("A fixed margin"), 0);
    webtoonGapMarginModeComboBox->addItem(tr("A share of the page"), 1);
    webtoonGapMarginModeComboBox->setToolTip(tr("What the blank kept around a drawing is measured in."));
    connect(webtoonGapMarginModeComboBox, qOverload<int>(&QComboBox::currentIndexChanged), this,
            &OptionsDialog::updateWebtoonMarginFields);
    marginModeRow->addWidget(webtoonGapMarginModeComboBox, 1);
    webtoonLayout->addLayout(marginModeRow);

    auto *marginPixelsRow = new QHBoxLayout();
    marginPixelsRow->addWidget(new QLabel(tr("Fixed margin"), webtoonBox));
    webtoonGapMarginPixelsSpinBox = new QSpinBox(webtoonBox);
    webtoonGapMarginPixelsSpinBox->setObjectName(QStringLiteral("webtoonGapMarginPixelsSpinBox"));
    webtoonGapMarginPixelsSpinBox->setRange(ReaderSettings::MinWebtoonGapMarginPixels,
                                            ReaderSettings::MaxWebtoonGapMarginPixels);
    webtoonGapMarginPixelsSpinBox->setSingleStep(1);
    webtoonGapMarginPixelsSpinBox->setSuffix(QStringLiteral(" px"));
    webtoonGapMarginPixelsSpinBox->setToolTip(tr("Stored pixels of blank kept on each side of a drawing."));
    marginPixelsRow->addWidget(webtoonGapMarginPixelsSpinBox, 1);
    webtoonLayout->addLayout(marginPixelsRow);

    auto *marginPercentRow = new QHBoxLayout();
    marginPercentRow->addWidget(new QLabel(tr("Margin share"), webtoonBox));
    webtoonGapMarginPercentSpinBox = new QDoubleSpinBox(webtoonBox);
    webtoonGapMarginPercentSpinBox->setObjectName(QStringLiteral("webtoonGapMarginPercentSpinBox"));
    webtoonGapMarginPercentSpinBox->setRange(ReaderSettings::MinWebtoonGapMarginPercent,
                                             ReaderSettings::MaxWebtoonGapMarginPercent);
    webtoonGapMarginPercentSpinBox->setSingleStep(0.5);
    webtoonGapMarginPercentSpinBox->setDecimals(1);
    webtoonGapMarginPercentSpinBox->setSuffix(QStringLiteral(" %"));
    webtoonGapMarginPercentSpinBox->setToolTip(tr("Share of the page width kept on each side of a drawing."));
    marginPercentRow->addWidget(webtoonGapMarginPercentSpinBox, 1);
    webtoonLayout->addLayout(marginPercentRow);

    auto *webtoonHint = new QLabel(tr("A webtoon is recognised automatically: pages much taller than they are wide, "
                                      "with the bottom and the top of consecutive pages continuing each other. "
                                      "Each drawing becomes a page, and the bottom of one file page is joined with "
                                      "the top of the next when they are two halves of one drawing. Page manga is "
                                      "never cut. A drawing you would rather read in two steps is corrected in "
                                      "the reader's manual cut, by drawing the cut line yourself; the floating "
                                      "panel over the page carries the same settings while you read."),
                                   webtoonBox);
    webtoonHint->setWordWrap(true);
    webtoonLayout->addWidget(webtoonHint);

    webtoonRestoreRecommendedButton = new QPushButton(tr("Restore the recommended values"), webtoonBox);
    webtoonRestoreRecommendedButton->setObjectName(QStringLiteral("webtoonRestoreRecommendedButton"));
    webtoonRestoreRecommendedButton->setToolTip(tr("The cutting values that work for most books"));
    connect(webtoonRestoreRecommendedButton, &QPushButton::clicked, this, [this] {
        const auto restored = ReaderSettings::withRecommendedWebtoonCuttingSettings(webtoonSettingsFromControls());
        applyWebtoonSettingsToControls(restored);
    });
    webtoonLayout->addWidget(webtoonRestoreRecommendedButton);

    webtoonClearCacheButton = new QPushButton(tr("Clear slice cache"), webtoonBox);
    webtoonClearCacheButton->setObjectName(QStringLiteral("webtoonClearCacheButton"));
    connect(webtoonClearCacheButton, &QPushButton::clicked, this, [] {
        YACReader::WebtoonCache::clear();
    });
    webtoonLayout->addWidget(webtoonClearCacheButton);

    layout->addWidget(webtoonBox);

    // The remaining general reader preferences, in the same YACReader.ini.
    // The page keeps the reader's labels, tooltips, ranges and the ring's
    // dependence on the circular switch, but writes only on Save.
    auto *displayBox = new QGroupBox(tr("Display"), page);
    auto *displayLayout = new QVBoxLayout(displayBox);
    showTimeInInformationCheckBox = new QCheckBox(tr("Show time in current page information label"), displayBox);
    showTimeInInformationCheckBox->setObjectName(QStringLiteral("showTimeInInformationCheckBox"));
    displayLayout->addWidget(showTimeInInformationCheckBox);
    layout->addWidget(displayBox);

    auto *historyBox = new QGroupBox(tr("Reading history"), page);
    auto *historyLayout = new QHBoxLayout(historyBox);
    historyLayout->addWidget(new QLabel(tr("Show the panel on the"), historyBox));
    historyPanelSideCombo = new QComboBox(historyBox);
    historyPanelSideCombo->setObjectName(QStringLiteral("historyPanelSideCombo"));
    historyPanelSideCombo->addItem(tr("Left"), 0);
    historyPanelSideCombo->addItem(tr("Right"), 1);
    historyLayout->addWidget(historyPanelSideCombo);
    historyLayout->addStretch();
    layout->addWidget(historyBox);

    auto *magnifierBox = new QGroupBox(tr("Magnifying glass"), page);
    auto *magnifierLayout = new QVBoxLayout(magnifierBox);
    magnifyingGlassCircularCheckBox = new QCheckBox(tr("Circular magnifying glass"), magnifierBox);
    magnifyingGlassCircularCheckBox->setObjectName(QStringLiteral("circularMagnifyingGlassCheckBox"));
    magnifyingGlassRingCheckBox = new QCheckBox(tr("Draw a ring around the circular magnifying glass"), magnifierBox);
    magnifyingGlassRingCheckBox->setObjectName(QStringLiteral("magnifyingGlassRingCheckBox"));
    magnifyingGlassEdgeEaseCheckBox = new QCheckBox(tr("Ease cursor movement toward the edges"), magnifierBox);
    magnifyingGlassEdgeEaseCheckBox->setObjectName(QStringLiteral("magnifyingGlassEdgeEaseCheckBox"));
    connect(magnifyingGlassCircularCheckBox, &QCheckBox::toggled, magnifyingGlassRingCheckBox, &QWidget::setEnabled);
    magnifierLayout->addWidget(magnifyingGlassCircularCheckBox);
    magnifierLayout->addWidget(magnifyingGlassRingCheckBox);
    magnifierLayout->addWidget(magnifyingGlassEdgeEaseCheckBox);
    layout->addWidget(magnifierBox);

    auto *scrollBox = new QGroupBox(tr("Scroll behavior"), page);
    auto *scrollLayout = new QVBoxLayout(scrollBox);
    disableScrollAnimationsCheckBox = new QCheckBox(tr("Disable scroll animations and smooth scrolling"), scrollBox);
    disableScrollAnimationsCheckBox->setObjectName(QStringLiteral("disableScrollAnimationsCheckBox"));
    doNotTurnPageOnScrollCheckBox = new QCheckBox(tr("Do not turn page using scroll"), scrollBox);
    doNotTurnPageOnScrollCheckBox->setObjectName(QStringLiteral("doNotTurnPageOnScrollCheckBox"));
    useSingleScrollStepToTurnPageCheckBox = new QCheckBox(tr("Use single scroll step to turn page"), scrollBox);
    useSingleScrollStepToTurnPageCheckBox->setObjectName(QStringLiteral("useSingleScrollStepToTurnPageCheckBox"));
    scrollLayout->addWidget(disableScrollAnimationsCheckBox);
    scrollLayout->addWidget(doNotTurnPageOnScrollCheckBox);
    scrollLayout->addWidget(useSingleScrollStepToTurnPageCheckBox);
    layout->addWidget(scrollBox);

    auto *mouseBox = new QGroupBox(tr("Mouse mode"), page);
    auto *mouseLayout = new QVBoxLayout(mouseBox);
    normalMouseModeRadioButton = new QRadioButton(tr("Only Back/Forward buttons can turn pages"), mouseBox);
    normalMouseModeRadioButton->setObjectName(QStringLiteral("normalMouseModeRadioButton"));
    leftRightNavigationMouseModeRadioButton = new QRadioButton(tr("Use the Left/Right buttons to turn pages."), mouseBox);
    leftRightNavigationMouseModeRadioButton->setObjectName(QStringLiteral("leftRightNavigationMouseModeRadioButton"));
    hotAreasMouseModeRadioButton = new QRadioButton(tr("Click the left or right half of the screen to turn pages."), mouseBox);
    hotAreasMouseModeRadioButton->setObjectName(QStringLiteral("hotAreasMouseModeRadioButton"));
    mouseLayout->addWidget(normalMouseModeRadioButton);
    mouseLayout->addWidget(leftRightNavigationMouseModeRadioButton);
    mouseLayout->addWidget(hotAreasMouseModeRadioButton);
    layout->addWidget(mouseBox);

    auto *escapeBox = new QGroupBox(tr("Escape key"), page);
    auto *escapeLayout = new QVBoxLayout(escapeBox);
    escapeQuitsRadioButton = new QRadioButton(tr("Quit the reader"), escapeBox);
    escapeQuitsRadioButton->setObjectName(QStringLiteral("escapeQuitsRadioButton"));
    escapeQuitsRadioButton->setToolTip(tr("Escape closes the reader, even while a mode is active."));
    escapeCancelsModeRadioButton = new QRadioButton(tr("Cancel the active mode"), escapeBox);
    escapeCancelsModeRadioButton->setObjectName(QStringLiteral("escapeCancelsModeRadioButton"));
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
    escapeLayout->addWidget(escapeQuitsRadioButton);
    escapeLayout->addWidget(escapeCancelsModeRadioButton);
    layout->addWidget(escapeBox);

    auto *goToBox = new QGroupBox(tr("Go To"), page);
    auto *goToLayout = new QVBoxLayout(goToBox);
    const auto addJumpRow = [goToBox, goToLayout](const QString &label, QSpinBox *&spin) {
        auto *row = new QHBoxLayout();
        row->addWidget(new QLabel(label, goToBox));
        spin = new QSpinBox(goToBox);
        spin->setRange(ReaderSettings::MinJumpStep, ReaderSettings::MaxJumpStep);
        spin->setToolTip(tr("How many pages a relative jump moves by default"));
        row->addWidget(spin, 1);
        goToLayout->addLayout(row);
    };
    addJumpRow(tr("Default jump (webtoon)"), webtoonJumpStepSpinBox);
    webtoonJumpStepSpinBox->setObjectName(QStringLiteral("webtoonJumpStepSpinBox"));
    addJumpRow(tr("Default jump (reader)"), readerJumpStepSpinBox);
    readerJumpStepSpinBox->setObjectName(QStringLiteral("readerJumpStepSpinBox"));
    auto *goToFieldRow = new QHBoxLayout();
    goToFieldRow->addWidget(new QLabel(tr("Go To window opens on"), goToBox));
    goToDefaultFieldCombo = new QComboBox(goToBox);
    goToDefaultFieldCombo->setObjectName(QStringLiteral("goToDefaultFieldCombo"));
    goToDefaultFieldCombo->addItem(tr("Page number"), 0);
    goToDefaultFieldCombo->addItem(tr("Relative jump"), 1);
    goToDefaultFieldCombo->setToolTip(tr("The field G opens on when the window does not remember the last one"));
    goToFieldRow->addWidget(goToDefaultFieldCombo, 1);
    goToLayout->addLayout(goToFieldRow);
    layout->addWidget(goToBox);

    layout->addStretch();
    updateRandomComicWeightFields();
    applyWebtoonSettingsToControls(ReaderSettings::WebtoonProcessingSettings());
    applyGeneralSettingsToControls(ReaderSettings::GeneralReaderSettings());
    scroll->setWidget(page);
    return scroll;
}

void OptionsDialog::updateRandomComicWeightFields()
{
    if (randomComicModeCombo == nullptr || randomUnreadWeightSpinBox == nullptr) {
        return;
    }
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

void OptionsDialog::updateOverlapLabel(int value)
{
    if (maxOverlapValue == nullptr) {
        return;
    }
    const bool notRecommended = value > 20;
    maxOverlapValue->setText(notRecommended
                                     ? tr("%1% (not recommended)").arg(value)
                                     : tr("%1%").arg(value));
    // An empty stylesheet restores the colour the theme gives the label.
    maxOverlapValue->setStyleSheet(notRecommended ? QStringLiteral("color:#c0392b;font-weight:bold;") : QString());
}

YACReader::ReaderSettings::WebtoonProcessingSettings OptionsDialog::webtoonSettingsFromControls() const
{
    YACReader::ReaderSettings::WebtoonProcessingSettings settings;
    if (webtoonSlicingCheckBox == nullptr) {
        return settings;
    }
    settings.convertWebtoonsToPages = webtoonSlicingCheckBox->isChecked();
    settings.openWebtoonsInProcessingMode = webtoonAutoEnterCheckBox->isChecked();
    settings.cutSaveAndExit = webtoonSaveExitRadioButton->isChecked();
    settings.cutAskUnsaved = webtoonCutAskUnsavedCheckBox->isChecked();
    settings.cutLineOverhang = webtoonCutLineOverhangSpinBox->value();
    settings.pageAspectLimit = webtoonPageAspectSpinBox->value();
    settings.minDrawingAspect = webtoonMinPanelAspectSpinBox->value();
    settings.emptyBandDrift = webtoonBandDriftSpinBox->value();
    settings.pageWidthTolerance = webtoonWidthToleranceSpinBox->value();
    settings.gapMode = webtoonGapModeComboBox->currentData().toInt();
    settings.gapMarginMode = webtoonGapMarginModeComboBox->currentData().toInt();
    settings.gapMarginPixels = webtoonGapMarginPixelsSpinBox->value();
    settings.gapMarginPercent = webtoonGapMarginPercentSpinBox->value();
    return settings;
}

void OptionsDialog::applyWebtoonSettingsToControls(const YACReader::ReaderSettings::WebtoonProcessingSettings &settings)
{
    if (webtoonSlicingCheckBox == nullptr) {
        return;
    }
    webtoonSlicingCheckBox->setChecked(settings.convertWebtoonsToPages);
    webtoonAutoEnterCheckBox->setChecked(settings.openWebtoonsInProcessingMode);
    webtoonSaveExitRadioButton->setChecked(settings.cutSaveAndExit);
    webtoonSaveStayRadioButton->setChecked(!settings.cutSaveAndExit);
    webtoonCutAskUnsavedCheckBox->setChecked(settings.cutAskUnsaved);
    webtoonCutLineOverhangSpinBox->setValue(settings.cutLineOverhang);
    webtoonPageAspectSpinBox->setValue(settings.pageAspectLimit);
    webtoonMinPanelAspectSpinBox->setValue(settings.minDrawingAspect);
    webtoonBandDriftSpinBox->setValue(settings.emptyBandDrift);
    webtoonWidthToleranceSpinBox->setValue(settings.pageWidthTolerance);
    webtoonGapModeComboBox->setCurrentIndex(qMax(0, webtoonGapModeComboBox->findData(settings.gapMode)));
    webtoonGapMarginModeComboBox->setCurrentIndex(
            qMax(0, webtoonGapMarginModeComboBox->findData(settings.gapMarginMode)));
    webtoonGapMarginPixelsSpinBox->setValue(settings.gapMarginPixels);
    webtoonGapMarginPercentSpinBox->setValue(settings.gapMarginPercent);
    updateWebtoonMarginFields();
    updateWebtoonCutAskHint();
}

void OptionsDialog::updateWebtoonMarginFields()
{
    if (webtoonGapMarginModeComboBox == nullptr || webtoonGapMarginPixelsSpinBox == nullptr ||
        webtoonGapMarginPercentSpinBox == nullptr) {
        return;
    }
    const bool percent = webtoonGapMarginModeComboBox->currentData().toInt() == 1;
    webtoonGapMarginPixelsSpinBox->setEnabled(!percent);
    webtoonGapMarginPercentSpinBox->setEnabled(percent);
}

void OptionsDialog::updateWebtoonCutAskHint()
{
    if (webtoonCutAskUnsavedCheckBox == nullptr || webtoonCutAskHintLabel == nullptr) {
        return;
    }
    const bool ask = webtoonCutAskUnsavedCheckBox->isChecked();
    webtoonCutAskHintLabel->setText(ask
                                            ? QString()
                                            : (webtoonUnsavedAnswerSaves
                                                       ? tr("Without asking, unsaved changes are saved.")
                                                       : tr("Without asking, unsaved changes are discarded.")));
    webtoonCutAskHintLabel->setVisible(!ask);
}

YACReader::ReaderSettings::GeneralReaderSettings OptionsDialog::generalSettingsFromControls() const
{
    ReaderSettings::GeneralReaderSettings settings;
    if (showTimeInInformationCheckBox == nullptr) {
        return settings;
    }
    settings.showTimeInInformation = showTimeInInformationCheckBox->isChecked();
    settings.historyPanelSide = historyPanelSideCombo->currentData().toInt();
    settings.magnifyingGlassCircular = magnifyingGlassCircularCheckBox->isChecked();
    settings.magnifyingGlassRing = magnifyingGlassRingCheckBox->isChecked();
    settings.magnifyingGlassEdgeEase = magnifyingGlassEdgeEaseCheckBox->isChecked();
    settings.disableScrollAnimations = disableScrollAnimationsCheckBox->isChecked();
    settings.doNotTurnPageOnScroll = doNotTurnPageOnScrollCheckBox->isChecked();
    settings.useSingleScrollStepToTurnPage = useSingleScrollStepToTurnPageCheckBox->isChecked();
    if (leftRightNavigationMouseModeRadioButton->isChecked()) {
        settings.mouseMode = 1;
    } else if (hotAreasMouseModeRadioButton->isChecked()) {
        settings.mouseMode = 2;
    } else {
        settings.mouseMode = 0;
    }
    settings.escapeKeyBehavior = escapeCancelsModeRadioButton->isChecked() ? 1 : 0;
    settings.readerJumpStep = readerJumpStepSpinBox->value();
    settings.webtoonJumpStep = webtoonJumpStepSpinBox->value();
    settings.goToDefaultField = goToDefaultFieldCombo->currentData().toInt();
    return settings;
}

void OptionsDialog::applyGeneralSettingsToControls(const YACReader::ReaderSettings::GeneralReaderSettings &settings)
{
    if (showTimeInInformationCheckBox == nullptr) {
        return;
    }
    showTimeInInformationCheckBox->setChecked(settings.showTimeInInformation);
    historyPanelSideCombo->setCurrentIndex(qMax(0, historyPanelSideCombo->findData(settings.historyPanelSide)));
    magnifyingGlassCircularCheckBox->setChecked(settings.magnifyingGlassCircular);
    magnifyingGlassRingCheckBox->setEnabled(settings.magnifyingGlassCircular);
    magnifyingGlassRingCheckBox->setChecked(settings.magnifyingGlassRing);
    magnifyingGlassEdgeEaseCheckBox->setChecked(settings.magnifyingGlassEdgeEase);
    disableScrollAnimationsCheckBox->setChecked(settings.disableScrollAnimations);
    doNotTurnPageOnScrollCheckBox->setChecked(settings.doNotTurnPageOnScroll);
    useSingleScrollStepToTurnPageCheckBox->setChecked(settings.useSingleScrollStepToTurnPage);
    normalMouseModeRadioButton->setChecked(settings.mouseMode == 0);
    leftRightNavigationMouseModeRadioButton->setChecked(settings.mouseMode == 1);
    hotAreasMouseModeRadioButton->setChecked(settings.mouseMode == 2);
    escapeQuitsRadioButton->setChecked(settings.escapeKeyBehavior == 0);
    escapeCancelsModeRadioButton->setChecked(settings.escapeKeyBehavior == 1);
    readerJumpStepSpinBox->setValue(settings.readerJumpStep);
    webtoonJumpStepSpinBox->setValue(settings.webtoonJumpStep);
    goToDefaultFieldCombo->setCurrentIndex(qMax(0, goToDefaultFieldCombo->findData(settings.goToDefaultField)));
}

YACReader::RandomComicPreferences OptionsDialog::randomPreferencesFromControls() const
{
    YACReader::RandomComicPreferences preferences;
    preferences.mode = static_cast<YACReader::RandomComicMode>(randomComicModeCombo->currentData().toInt());
    preferences.unreadWeight = randomUnreadWeightSpinBox->value();
    preferences.startedWeight = randomStartedWeightSpinBox->value();
    preferences.readWeight = randomReadWeightSpinBox->value();
    preferences.recentUpdateEnabled = randomRecentCheckBox->isChecked();
    preferences.recentUpdateDays = randomRecentDaysSpinBox->value();
    preferences.recentUpdateMultiplier = randomRecentMultiplierSpinBox->value();
    preferences.historyLimit = randomHistoryLimitSpinBox->value();
    preferences.historyMinMultiplier = randomHistoryMinMultiplierSpinBox->value();
    return preferences;
}

void OptionsDialog::loadReaderSettings()
{
    if (randomComicModeCombo == nullptr || readerEnlargeImagesCheckBox == nullptr || spreadJoinCheckBox == nullptr ||
        maxOverlapSlider == nullptr || webtoonSlicingCheckBox == nullptr || webtoonPageAspectSpinBox == nullptr ||
        showTimeInInformationCheckBox == nullptr || goToDefaultFieldCombo == nullptr) {
        return;
    }

    const auto randomPreferences = YACReader::randomComicPreferences();
    {
        const QSignalBlocker modeBlocker(randomComicModeCombo);
        randomComicModeCombo->setCurrentIndex(
                qMax(0, randomComicModeCombo->findData(static_cast<int>(randomPreferences.mode))));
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
    loadedRandomPreferences = randomPreferencesFromControls();

    const auto displaySettings = YACReader::ReaderSettings::loadDisplaySettings();
    readerEnlargeImagesCheckBox->setChecked(displaySettings.enlargeImages);
    readerCoverSinglePageCheckBox->setChecked(displaySettings.coverAsSinglePage);
    readerDoublePageShadowCheckBox->setChecked(displaySettings.doublePageShadow);
    readerScalingMethodCombo->setCurrentIndex(
            qBound(YACReader::ReaderSettings::MinScalingMethod,
                   displaySettings.scalingMethod,
                   YACReader::ReaderSettings::MaxScalingMethod));
    loadedDisplaySettings = displaySettings;

    const auto spreadSettings = YACReader::ReaderSettings::loadSpreadJoinSettings();
    spreadJoinCheckBox->setChecked(spreadSettings.joinSpreads);
    spreadJoinContinuousCheckBox->setChecked(spreadSettings.joinInContinuousScroll);
    spreadSensitivityCombo->setCurrentIndex(
            qMax(0, spreadSensitivityCombo->findData(spreadSettings.sensitivity)));
    {
        const QSignalBlocker blocker(maxOverlapSlider);
        maxOverlapSlider->setValue(spreadSettings.maxOverlap);
    }
    updateOverlapLabel(maxOverlapSlider->value());
    loadedSpreadJoinSettings = spreadSettings;

    const auto webtoonSettings = ReaderSettings::loadWebtoonProcessingSettings();
    webtoonUnsavedAnswerSaves = ReaderSettings::webtoonCutUnsavedAnswerSaves();
    applyWebtoonSettingsToControls(webtoonSettings);
    loadedWebtoonProcessingSettings = webtoonSettings;

    const auto generalSettings = ReaderSettings::loadGeneralReaderSettings();
    applyGeneralSettingsToControls(generalSettings);
    loadedGeneralSettings = generalSettings;
}

void OptionsDialog::saveReaderSettings()
{
    if (randomComicModeCombo == nullptr || readerEnlargeImagesCheckBox == nullptr || spreadJoinCheckBox == nullptr ||
        maxOverlapSlider == nullptr || webtoonSlicingCheckBox == nullptr || webtoonPageAspectSpinBox == nullptr ||
        showTimeInInformationCheckBox == nullptr || goToDefaultFieldCombo == nullptr) {
        return;
    }

    const auto randomPreferences = randomPreferencesFromControls();
    YACReader::saveRandomComicPreferences(randomPreferences, loadedRandomPreferences);
    loadedRandomPreferences = randomPreferences;

    ReaderSettings::DisplaySettings displaySettings;
    displaySettings.enlargeImages = readerEnlargeImagesCheckBox->isChecked();
    displaySettings.coverAsSinglePage = readerCoverSinglePageCheckBox->isChecked();
    displaySettings.doublePageShadow = readerDoublePageShadowCheckBox->isChecked();
    displaySettings.scalingMethod = readerScalingMethodCombo->currentIndex();
    ReaderSettings::saveDisplaySettings(displaySettings, loadedDisplaySettings);
    loadedDisplaySettings = displaySettings;

    ReaderSettings::SpreadJoinSettings spreadSettings;
    spreadSettings.joinSpreads = spreadJoinCheckBox->isChecked();
    spreadSettings.joinInContinuousScroll = spreadJoinContinuousCheckBox->isChecked();
    spreadSettings.sensitivity = spreadSensitivityCombo->currentData().toInt();
    spreadSettings.maxOverlap = maxOverlapSlider->value();
    ReaderSettings::saveSpreadJoinSettings(spreadSettings, loadedSpreadJoinSettings);
    loadedSpreadJoinSettings = spreadSettings;

    const auto webtoonSettings = webtoonSettingsFromControls();
    ReaderSettings::saveWebtoonProcessingSettings(webtoonSettings, loadedWebtoonProcessingSettings);
    loadedWebtoonProcessingSettings = webtoonSettings;

    const auto generalSettings = generalSettingsFromControls();
    ReaderSettings::saveGeneralReaderSettings(generalSettings, loadedGeneralSettings);
    loadedGeneralSettings = generalSettings;
}

void OptionsDialog::setOcrLibraryRootProvider(std::function<QString()> provider)
{
    ocrLibraryRootProvider = std::move(provider);
    updateOcrDirectoryState();
}

QString OptionsDialog::ocrLibraryRoot() const
{
    return ocrLibraryRootProvider ? ocrLibraryRootProvider().trimmed() : QString();
}

QString OptionsDialog::resolvedOcrOutputDirectory() const
{
    if (ocrOutputEdit == nullptr) {
        return { };
    }

    const QString chosen = ocrOutputEdit->text().trimmed();
    if (!chosen.isEmpty()) {
        return chosen;
    }

    const QString root = ocrLibraryRoot();
    if (root.isEmpty()) {
        return { };
    }
    return YACReader::OcrCapture::defaultOutputDirectory(root);
}

void OptionsDialog::loadOcrSettings()
{
    if (ocrOutputEdit == nullptr) {
        return;
    }

    YACReader::OcrCapture::Settings loaded = YACReader::OcrCapture::loadCaptureSettings();
    if (loaded.textFontSize <= 0) {
        loaded.textFontSize = defaultOcrTextFontSize();
    }
    ocrLoadedSettings = loaded;
    ocrLoadedNoteOnTurnedPage = YACReader::OcrCapture::noteOnTurnedPage();

    ocrOutputEdit->setText(loaded.outputDirectory);
    ocrTemplateEdit->setText(loaded.fileNameTemplate);
    ocrConflictCombo->setCurrentIndex(qMax(0, ocrConflictCombo->findData(loaded.conflictPolicy)));
    ocrConversionCombo->setCurrentIndex(qMax(0, ocrConversionCombo->findData(loaded.autoConversion)));
    ocrTextFontSizeSpin->setValue(qBound(YACReader::OcrCapture::MinTextFontSize,
                                         loaded.textFontSize,
                                         YACReader::OcrCapture::MaxTextFontSize));
    ocrExitAfterSaveCheck->setChecked(loaded.exitAfterSave);
    ocrBalanceFileNameCheck->setChecked(loaded.balanceFileName);
    ocrPathLengthSpin->setValue(loaded.pathLengthLimit);
    ocrNoteOnRotatedPageCheck->setChecked(ocrLoadedNoteOnTurnedPage);
    updateOcrDirectoryState();
}

void OptionsDialog::saveOcrSettings()
{
    if (ocrOutputEdit == nullptr) {
        return;
    }

    YACReader::OcrCapture::Settings current = ocrLoadedSettings;
    current.outputDirectory = ocrOutputEdit->text().trimmed();
    const QString pattern = ocrTemplateEdit->text().trimmed();
    current.fileNameTemplate = pattern.isEmpty() ? YACReader::OcrCapture::defaultFileTemplate() : pattern;
    current.conflictPolicy = ocrConflictCombo->currentData().toString();
    current.autoConversion = ocrConversionCombo->currentData().toString();
    current.textFontSize = ocrTextFontSizeSpin->value();
    current.exitAfterSave = ocrExitAfterSaveCheck->isChecked();
    current.balanceFileName = ocrBalanceFileNameCheck->isChecked();
    current.pathLengthLimit = ocrPathLengthSpin->value();

    YACReader::OcrCapture::saveCaptureSettings(current, ocrLoadedSettings);
    ocrLoadedSettings = current;

    const bool noteOnTurnedPage = ocrNoteOnRotatedPageCheck->isChecked();
    if (noteOnTurnedPage != ocrLoadedNoteOnTurnedPage) {
        YACReader::OcrCapture::saveNoteOnTurnedPage(noteOnTurnedPage);
        ocrLoadedNoteOnTurnedPage = noteOnTurnedPage;
    }
}

void OptionsDialog::updateOcrDirectoryState()
{
    if (ocrOpenOutputButton == nullptr || ocrDefaultDirectoryLabel == nullptr || ocrOutputEdit == nullptr) {
        return;
    }

    const QString root = ocrLibraryRoot();
    const QString defaultDir = root.isEmpty() ? QString() : YACReader::OcrCapture::defaultOutputDirectory(root);
    if (defaultDir.isEmpty()) {
        ocrDefaultDirectoryLabel->setText(
                tr("No library is selected. A folder entered above is still used for every capture."));
    } else {
        ocrDefaultDirectoryLabel->setText(tr("Current library default: %1").arg(QDir::toNativeSeparators(defaultDir)));
    }

    const bool hasChosen = !ocrOutputEdit->text().trimmed().isEmpty();
    ocrOpenOutputButton->setEnabled(hasChosen || !defaultDir.isEmpty());
    ocrResetOutputButton->setEnabled(hasChosen);
}

void OptionsDialog::browseOcrOutputDirectory()
{
    const QString root = ocrLibraryRoot();
    QString start = ocrOutputEdit->text().trimmed();
    if (start.isEmpty() && !root.isEmpty()) {
        const QString defaultDir = YACReader::OcrCapture::defaultOutputDirectory(root);
        start = QFileInfo::exists(defaultDir) ? defaultDir : root;
    }
    const QString directory = QFileDialog::getExistingDirectory(this, tr("Choose the capture folder"), start);
    if (!directory.isEmpty()) {
        ocrOutputEdit->setText(directory);
    }
}

void OptionsDialog::openOcrOutputDirectory()
{
    const QString directory = resolvedOcrOutputDirectory();
    if (directory.isEmpty()) {
        QMessageBox::information(this, tr("Open capture folder"), tr("Choose a folder first"));
        return;
    }
    if (!QDir().mkpath(directory)) {
        QMessageBox::warning(this, tr("Open capture folder"), tr("Could not create %1").arg(directory));
        return;
    }
    if (!QDesktopServices::openUrl(QUrl::fromLocalFile(directory))) {
        QMessageBox::warning(this, tr("Open capture folder"), tr("Could not open %1").arg(directory));
    }
}

void OptionsDialog::clearOcrOutputDirectory()
{
    ocrOutputEdit->clear();
}

void OptionsDialog::openOcrModels()
{
    if (ocrModelStore == nullptr) {
        ocrModelStore = new Ocr::ModelStore(this);
    }
    if (ocrModelManagerDialog == nullptr) {
        ocrModelManagerDialog = new Ocr::ModelManagerDialog(ocrModelStore, this);
    }
    ocrModelManagerDialog->show();
    ocrModelManagerDialog->raise();
    ocrModelManagerDialog->activateWindow();
}

void OptionsDialog::showEvent(QShowEvent *event)
{
    YACReaderOptionsDialog::showEvent(event);
    // The dialog lives for the whole application session; the reader or its
    // Shift+S panel may have changed the OCR or reader settings while it was hidden.
    loadOcrSettings();
    loadReaderSettings();
    updateOptions->setAutomaticCheckEnabled(YACReader::AppUpdate::readUpdatePreferences().autoCheck);
}

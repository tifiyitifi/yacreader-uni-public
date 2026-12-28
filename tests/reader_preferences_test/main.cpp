// Shared reader settings: the reader's path, basic display preferences and
// changed-only writes.
#include "reader_settings.h"
#include "webtoon_cache_storage.h"
#include "yacreader_global.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QScopeGuard>
#include <QSettings>
#include <QStandardPaths>
#include <QtTest>

using namespace YACReader::ReaderSettings;

class ReaderPreferencesTest : public QObject
{
    Q_OBJECT

private slots:
    void theReaderSettingsPathIsAvailableFromTheSharedHelper();
    void theDisplaySettingsRoundTripAndKeepTheirDefaults();
    void savingOnlyTheChangedDisplaySettingLeavesAnExternalWriteAlone();
    void theSpreadJoinSettingsRoundTripAndKeepTheirDefaults();
    void savingOnlyTheChangedSpreadJoinSettingLeavesAnExternalWriteAlone();
    void theWebtoonProcessingSettingsRoundTripAndKeepTheirDefaults();
    void savingOnlyTheChangedWebtoonProcessingSettingLeavesAnExternalWriteAlone();
    void clearingTheWebtoonCacheRemovesOnlyItsFiles();
    void theWebtoonCacheIsTheReadersFolderFromEitherApplication();
    void theGeneralReaderPreferencesRoundTripAndKeepTheirDefaults();
    void savingOnlyTheChangedGeneralReaderPreferenceLeavesAnExternalWriteAlone();

private:
    void removeDisplayKeys();
    void removeSpreadJoinKeys();
    void removeWebtoonProcessingKeys();
    void removeGeneralPreferenceKeys();
};

void ReaderPreferencesTest::removeDisplayKeys()
{
    QSettings settings(readerSettingsFilePath(), QSettings::IniFormat);
    settings.remove(QStringLiteral("ENLARGE_IMAGES"));
    settings.remove(QStringLiteral("COVER_IS_SP"));
    settings.remove(QStringLiteral("DOUBLE_PAGE_SHADOW"));
    settings.remove(QStringLiteral("SCALING_METHOD"));
    settings.sync();
}

void ReaderPreferencesTest::removeSpreadJoinKeys()
{
    QSettings settings(readerSettingsFilePath(), QSettings::IniFormat);
    settings.remove(QStringLiteral("SPREAD_JOIN"));
    settings.remove(QStringLiteral("SPREAD_JOIN_CONTINUOUS"));
    settings.remove(QStringLiteral("SPREAD_JOIN_SENSITIVITY"));
    settings.remove(QStringLiteral("SPREAD_JOIN_MAX_OVERLAP"));
    settings.sync();
}

void ReaderPreferencesTest::removeWebtoonProcessingKeys()
{
    QSettings settings(readerSettingsFilePath(), QSettings::IniFormat);
    settings.remove(QStringLiteral("WEBTOON_SLICING"));
    settings.remove(QStringLiteral("WEBTOON_PROCESSING_AUTO_ENTER"));
    settings.remove(QStringLiteral("WEBTOON_CUT_SAVE_AND_EXIT"));
    settings.remove(QStringLiteral("WEBTOON_CUT_ASK_UNSAVED"));
    settings.remove(QStringLiteral("WEBTOON_CUT_UNSAVED_ANSWER"));
    settings.remove(QStringLiteral("WEBTOON_CUT_LINE_OVERHANG"));
    settings.remove(QStringLiteral("WEBTOON_PAGE_ASPECT"));
    settings.remove(QStringLiteral("WEBTOON_MIN_PANEL_ASPECT"));
    settings.remove(QStringLiteral("WEBTOON_BAND_DRIFT"));
    settings.remove(QStringLiteral("WEBTOON_WIDTH_TOLERANCE"));
    settings.remove(QStringLiteral("WEBTOON_GAP_MODE"));
    settings.remove(QStringLiteral("WEBTOON_GAP_MARGIN_MODE"));
    settings.remove(QStringLiteral("WEBTOON_GAP_MARGIN_PIXELS"));
    settings.remove(QStringLiteral("WEBTOON_GAP_MARGIN_PERCENT"));
    settings.sync();
}

void ReaderPreferencesTest::removeGeneralPreferenceKeys()
{
    QSettings settings(readerSettingsFilePath(), QSettings::IniFormat);
    settings.remove(QStringLiteral("SHOW_TIME_IN_INFO"));
    settings.remove(QStringLiteral("HISTORY_PANEL_SIDE"));
    settings.remove(QStringLiteral("MAG_GLASS_CIRCULAR"));
    settings.remove(QStringLiteral("MAG_GLASS_RING"));
    settings.remove(QStringLiteral("MAG_GLASS_EDGE_EASE"));
    settings.remove(QStringLiteral("DISABLE_SCROLL_ANIMATION"));
    settings.remove(QStringLiteral("DO_NOT_TURN_PAGE_ON_SCROLL"));
    settings.remove(QStringLiteral("USE_SINGLE_SCROLL_STEP_TO_TURN_PAGE"));
    settings.remove(QStringLiteral("MOUSE_MODE"));
    settings.remove(QStringLiteral("ESCAPE_KEY_BEHAVIOR"));
    settings.remove(QStringLiteral("READER_JUMP_STEP"));
    settings.remove(QStringLiteral("WEBTOON_JUMP_STEP"));
    settings.remove(QStringLiteral("READER_GOTO_DEFAULT_FIELD"));
    settings.sync();
}

void ReaderPreferencesTest::theReaderSettingsPathIsAvailableFromTheSharedHelper()
{
    const QString original = QCoreApplication::applicationName();
    const auto restore = qScopeGuard([&original] { QCoreApplication::setApplicationName(original); });

    QCoreApplication::setApplicationName(QStringLiteral("YACReaderLibrary" YACREADER_APP_NAME_SUFFIX));
    const QFileInfo fromLibrary(readerSettingsFilePath());
    QCOMPARE(fromLibrary.fileName(), QStringLiteral("YACReader.ini"));
    QCOMPARE(QFileInfo(fromLibrary.absolutePath()).fileName(), QStringLiteral("YACReader" YACREADER_APP_NAME_SUFFIX));
    QVERIFY(!fromLibrary.absoluteFilePath().contains(QStringLiteral("YACReaderLibrary")));

    QCoreApplication::setApplicationName(QStringLiteral("YACReader" YACREADER_APP_NAME_SUFFIX));
    QCOMPARE(QDir::cleanPath(readerSettingsFilePath()),
             QDir::cleanPath(YACReader::getSettingsPath() + QStringLiteral("/YACReader.ini")));
}

void ReaderPreferencesTest::theDisplaySettingsRoundTripAndKeepTheirDefaults()
{
    removeDisplayKeys();

    const DisplaySettings defaults = loadDisplaySettings();
    QVERIFY(defaults.enlargeImages);
    QVERIFY(defaults.coverAsSinglePage);
    QVERIFY(!defaults.doublePageShadow);
    QCOMPARE(defaults.scalingMethod, 2);

    DisplaySettings saved;
    saved.enlargeImages = false;
    saved.coverAsSinglePage = false;
    saved.doublePageShadow = true;
    saved.scalingMethod = 3;
    saveDisplaySettings(saved, defaults);

    const DisplaySettings loaded = loadDisplaySettings();
    QCOMPARE(loaded.enlargeImages, saved.enlargeImages);
    QCOMPARE(loaded.coverAsSinglePage, saved.coverAsSinglePage);
    QCOMPARE(loaded.doublePageShadow, saved.doublePageShadow);
    QCOMPARE(loaded.scalingMethod, saved.scalingMethod);

    // An out-of-range scaling method falls back to Lanczos.
    QSettings raw(readerSettingsFilePath(), QSettings::IniFormat);
    raw.setValue(QStringLiteral("SCALING_METHOD"), 99);
    raw.sync();
    QCOMPARE(loadDisplaySettings().scalingMethod, 2);
    raw.setValue(QStringLiteral("SCALING_METHOD"), -1);
    raw.sync();
    QCOMPARE(loadDisplaySettings().scalingMethod, 2);

    removeDisplayKeys();
}

void ReaderPreferencesTest::savingOnlyTheChangedDisplaySettingLeavesAnExternalWriteAlone()
{
    removeDisplayKeys();

    DisplaySettings initial;
    initial.enlargeImages = true;
    initial.coverAsSinglePage = true;
    initial.doublePageShadow = false;
    initial.scalingMethod = 2;
    saveDisplaySettings(initial, DisplaySettings());

    const DisplaySettings loaded = loadDisplaySettings();

    // Another process (the reader's Options) writes while the library's Options
    // dialog is open. Its changes must not be rewritten by the library Save when
    // the library did not edit those fields.
    QSettings external(readerSettingsFilePath(), QSettings::IniFormat);
    external.setValue(QStringLiteral("DOUBLE_PAGE_SHADOW"), true);
    external.setValue(QStringLiteral("SCALING_METHOD"), 3);
    external.sync();

    DisplaySettings changed = loaded;
    changed.enlargeImages = false;
    saveDisplaySettings(changed, loaded);

    QSettings stored(readerSettingsFilePath(), QSettings::IniFormat);
    QVERIFY(!stored.value(QStringLiteral("ENLARGE_IMAGES"), true).toBool());
    QVERIFY(stored.value(QStringLiteral("DOUBLE_PAGE_SHADOW"), false).toBool());
    QCOMPARE(stored.value(QStringLiteral("SCALING_METHOD")).toInt(), 3);

    removeDisplayKeys();
}

void ReaderPreferencesTest::theSpreadJoinSettingsRoundTripAndKeepTheirDefaults()
{
    removeSpreadJoinKeys();

    const SpreadJoinSettings defaults = loadSpreadJoinSettings();
    QVERIFY(defaults.joinSpreads);
    QVERIFY(defaults.joinInContinuousScroll);
    QCOMPARE(defaults.sensitivity, 1);
    QCOMPARE(defaults.maxOverlap, 12);

    SpreadJoinSettings saved;
    saved.joinSpreads = false;
    saved.joinInContinuousScroll = false;
    saved.sensitivity = 0;
    saved.maxOverlap = 30;
    saveSpreadJoinSettings(saved, defaults);

    const SpreadJoinSettings loaded = loadSpreadJoinSettings();
    QCOMPARE(loaded.joinSpreads, saved.joinSpreads);
    QCOMPARE(loaded.joinInContinuousScroll, saved.joinInContinuousScroll);
    QCOMPARE(loaded.sensitivity, saved.sensitivity);
    QCOMPARE(loaded.maxOverlap, saved.maxOverlap);

    QSettings raw(readerSettingsFilePath(), QSettings::IniFormat);
    // 3 was the retired Custom preset, which behaved as Balanced.
    raw.setValue(QStringLiteral("SPREAD_JOIN_SENSITIVITY"), 3);
    raw.sync();
    QCOMPARE(loadSpreadJoinSettings().sensitivity, 1);
    raw.setValue(QStringLiteral("SPREAD_JOIN_SENSITIVITY"), 99);
    raw.sync();
    QCOMPARE(loadSpreadJoinSettings().sensitivity, 1);
    raw.setValue(QStringLiteral("SPREAD_JOIN_SENSITIVITY"), -1);
    raw.sync();
    QCOMPARE(loadSpreadJoinSettings().sensitivity, 1);
    raw.setValue(QStringLiteral("SPREAD_JOIN_SENSITIVITY"), 2);
    raw.sync();
    QCOMPARE(loadSpreadJoinSettings().sensitivity, 2);

    raw.setValue(QStringLiteral("SPREAD_JOIN_MAX_OVERLAP"), 51);
    raw.sync();
    QCOMPARE(loadSpreadJoinSettings().maxOverlap, 50);
    raw.setValue(QStringLiteral("SPREAD_JOIN_MAX_OVERLAP"), -3);
    raw.sync();
    QCOMPARE(loadSpreadJoinSettings().maxOverlap, 0);

    removeSpreadJoinKeys();
}

void ReaderPreferencesTest::savingOnlyTheChangedSpreadJoinSettingLeavesAnExternalWriteAlone()
{
    removeSpreadJoinKeys();

    SpreadJoinSettings initial;
    SpreadJoinSettings opposite;
    opposite.joinSpreads = false;
    opposite.joinInContinuousScroll = false;
    opposite.sensitivity = 0;
    opposite.maxOverlap = 0;
    saveSpreadJoinSettings(initial, opposite);

    const SpreadJoinSettings loaded = loadSpreadJoinSettings();
    QVERIFY(loaded.joinSpreads);
    QVERIFY(loaded.joinInContinuousScroll);
    QCOMPARE(loaded.sensitivity, 1);
    QCOMPARE(loaded.maxOverlap, 12);

    // Another process (the reader's Options) writes while the library's Options
    // dialog is open. Its changes must not be rewritten by the library Save when
    // the library did not edit those fields.
    QSettings external(readerSettingsFilePath(), QSettings::IniFormat);
    external.setValue(QStringLiteral("SPREAD_JOIN_CONTINUOUS"), false);
    external.setValue(QStringLiteral("SPREAD_JOIN_MAX_OVERLAP"), 30);
    external.sync();

    // A Save with no edited field writes nothing and leaves the external values.
    saveSpreadJoinSettings(loaded, loaded);
    QSettings stored(readerSettingsFilePath(), QSettings::IniFormat);
    QVERIFY(!stored.value(QStringLiteral("SPREAD_JOIN_CONTINUOUS"), true).toBool());
    QCOMPARE(stored.value(QStringLiteral("SPREAD_JOIN_MAX_OVERLAP")).toInt(), 30);

    SpreadJoinSettings changed = loaded;
    changed.joinSpreads = false;
    saveSpreadJoinSettings(changed, loaded);

    QVERIFY(!stored.value(QStringLiteral("SPREAD_JOIN"), true).toBool());
    QVERIFY(!stored.value(QStringLiteral("SPREAD_JOIN_CONTINUOUS"), true).toBool());
    QCOMPARE(stored.value(QStringLiteral("SPREAD_JOIN_MAX_OVERLAP")).toInt(), 30);
    QCOMPARE(stored.value(QStringLiteral("SPREAD_JOIN_SENSITIVITY")).toInt(), 1);

    removeSpreadJoinKeys();
}

void ReaderPreferencesTest::theWebtoonProcessingSettingsRoundTripAndKeepTheirDefaults()
{
    removeWebtoonProcessingKeys();

    const WebtoonProcessingSettings defaults = loadWebtoonProcessingSettings();
    QVERIFY(!defaults.convertWebtoonsToPages);
    QVERIFY(defaults.openWebtoonsInProcessingMode);
    QVERIFY(!defaults.cutSaveAndExit);
    QVERIFY(defaults.cutAskUnsaved);
    QCOMPARE(defaults.cutLineOverhang, 24);
    QCOMPARE(defaults.pageAspectLimit, 2.0);
    QCOMPARE(defaults.minDrawingAspect, 0.45);
    QCOMPARE(defaults.emptyBandDrift, 3);
    QCOMPARE(defaults.pageWidthTolerance, 1);
    QCOMPARE(defaults.gapMode, 0);
    QCOMPARE(defaults.gapMarginMode, 0);
    QCOMPARE(defaults.gapMarginPixels, 5);
    QCOMPARE(defaults.gapMarginPercent, 2.0);
    QVERIFY(webtoonCutUnsavedAnswerSaves());

    WebtoonProcessingSettings saved;
    saved.convertWebtoonsToPages = true;
    saved.openWebtoonsInProcessingMode = false;
    saved.cutSaveAndExit = true;
    saved.cutAskUnsaved = false;
    saved.cutLineOverhang = 80;
    saved.pageAspectLimit = 3.5;
    saved.minDrawingAspect = 0.8;
    saved.emptyBandDrift = 12;
    saved.pageWidthTolerance = 4;
    saved.gapMode = 1;
    saved.gapMarginMode = 1;
    saved.gapMarginPixels = 20;
    saved.gapMarginPercent = 4.5;
    saveWebtoonProcessingSettings(saved, defaults);

    const WebtoonProcessingSettings loaded = loadWebtoonProcessingSettings();
    QCOMPARE(loaded.convertWebtoonsToPages, saved.convertWebtoonsToPages);
    QCOMPARE(loaded.openWebtoonsInProcessingMode, saved.openWebtoonsInProcessingMode);
    QCOMPARE(loaded.cutSaveAndExit, saved.cutSaveAndExit);
    QCOMPARE(loaded.cutAskUnsaved, saved.cutAskUnsaved);
    QCOMPARE(loaded.cutLineOverhang, saved.cutLineOverhang);
    QCOMPARE(loaded.pageAspectLimit, saved.pageAspectLimit);
    QCOMPARE(loaded.minDrawingAspect, saved.minDrawingAspect);
    QCOMPARE(loaded.emptyBandDrift, saved.emptyBandDrift);
    QCOMPARE(loaded.pageWidthTolerance, saved.pageWidthTolerance);
    QCOMPARE(loaded.gapMode, saved.gapMode);
    QCOMPARE(loaded.gapMarginMode, saved.gapMarginMode);
    QCOMPARE(loaded.gapMarginPixels, saved.gapMarginPixels);
    QCOMPARE(loaded.gapMarginPercent, saved.gapMarginPercent);

    QSettings raw(readerSettingsFilePath(), QSettings::IniFormat);
    raw.setValue(QStringLiteral("WEBTOON_CUT_LINE_OVERHANG"), 999);
    raw.setValue(QStringLiteral("WEBTOON_PAGE_ASPECT"), 9.0);
    raw.setValue(QStringLiteral("WEBTOON_MIN_PANEL_ASPECT"), -1.0);
    raw.setValue(QStringLiteral("WEBTOON_BAND_DRIFT"), 80);
    raw.setValue(QStringLiteral("WEBTOON_WIDTH_TOLERANCE"), -2);
    raw.setValue(QStringLiteral("WEBTOON_GAP_MODE"), 7);
    raw.setValue(QStringLiteral("WEBTOON_GAP_MARGIN_MODE"), 9);
    raw.setValue(QStringLiteral("WEBTOON_GAP_MARGIN_PIXELS"), 500);
    raw.setValue(QStringLiteral("WEBTOON_GAP_MARGIN_PERCENT"), 99.0);
    raw.sync();

    WebtoonProcessingSettings clamped = loadWebtoonProcessingSettings();
    QCOMPARE(clamped.cutLineOverhang, 200);
    QCOMPARE(clamped.pageAspectLimit, 4.0);
    QCOMPARE(clamped.minDrawingAspect, 0.0);
    QCOMPARE(clamped.emptyBandDrift, 64);
    QCOMPARE(clamped.pageWidthTolerance, 0);
    QCOMPARE(clamped.gapMode, 0);
    QCOMPARE(clamped.gapMarginMode, 0);
    QCOMPARE(clamped.gapMarginPixels, 100);
    QCOMPARE(clamped.gapMarginPercent, 10.0);

    raw.setValue(QStringLiteral("WEBTOON_CUT_LINE_OVERHANG"), -1);
    raw.setValue(QStringLiteral("WEBTOON_PAGE_ASPECT"), -2.0);
    raw.setValue(QStringLiteral("WEBTOON_MIN_PANEL_ASPECT"), 3.0);
    raw.setValue(QStringLiteral("WEBTOON_BAND_DRIFT"), -5);
    raw.setValue(QStringLiteral("WEBTOON_WIDTH_TOLERANCE"), 20);
    raw.setValue(QStringLiteral("WEBTOON_GAP_MARGIN_PIXELS"), -5);
    raw.setValue(QStringLiteral("WEBTOON_GAP_MARGIN_PERCENT"), -2.0);
    raw.setValue(QStringLiteral("WEBTOON_CUT_UNSAVED_ANSWER"), 1);
    raw.sync();

    clamped = loadWebtoonProcessingSettings();
    QCOMPARE(clamped.cutLineOverhang, 0);
    QCOMPARE(clamped.pageAspectLimit, 0.0);
    QCOMPARE(clamped.minDrawingAspect, 1.0);
    QCOMPARE(clamped.emptyBandDrift, 0);
    QCOMPARE(clamped.pageWidthTolerance, 10);
    QCOMPARE(clamped.gapMarginPixels, 0);
    QCOMPARE(clamped.gapMarginPercent, 0.0);
    QVERIFY(!webtoonCutUnsavedAnswerSaves());

    raw.setValue(QStringLiteral("WEBTOON_CUT_UNSAVED_ANSWER"), 0);
    raw.sync();
    QVERIFY(webtoonCutUnsavedAnswerSaves());

    removeWebtoonProcessingKeys();
}

void ReaderPreferencesTest::savingOnlyTheChangedWebtoonProcessingSettingLeavesAnExternalWriteAlone()
{
    removeWebtoonProcessingKeys();

    WebtoonProcessingSettings initial;
    WebtoonProcessingSettings opposite;
    opposite.convertWebtoonsToPages = true;
    opposite.openWebtoonsInProcessingMode = false;
    opposite.cutSaveAndExit = true;
    opposite.cutAskUnsaved = false;
    opposite.cutLineOverhang = 200;
    opposite.pageAspectLimit = 4.0;
    opposite.minDrawingAspect = 1.0;
    opposite.emptyBandDrift = 64;
    opposite.pageWidthTolerance = 10;
    opposite.gapMode = 1;
    opposite.gapMarginMode = 1;
    opposite.gapMarginPixels = 100;
    opposite.gapMarginPercent = 10.0;
    saveWebtoonProcessingSettings(initial, opposite);

    const WebtoonProcessingSettings loaded = loadWebtoonProcessingSettings();
    QVERIFY(!loaded.convertWebtoonsToPages);
    QCOMPARE(loaded.pageAspectLimit, 2.0);

    QSettings external(readerSettingsFilePath(), QSettings::IniFormat);
    external.setValue(QStringLiteral("WEBTOON_PAGE_ASPECT"), 3.5);
    external.setValue(QStringLiteral("WEBTOON_GAP_MODE"), 1);
    external.setValue(QStringLiteral("WEBTOON_CUT_UNSAVED_ANSWER"), 1);
    external.sync();

    // A Save with no edited field writes nothing and leaves the external values.
    saveWebtoonProcessingSettings(loaded, loaded);
    QSettings stored(readerSettingsFilePath(), QSettings::IniFormat);
    QCOMPARE(stored.value(QStringLiteral("WEBTOON_PAGE_ASPECT")).toDouble(), 3.5);
    QCOMPARE(stored.value(QStringLiteral("WEBTOON_GAP_MODE")).toInt(), 1);
    QCOMPARE(stored.value(QStringLiteral("WEBTOON_CUT_UNSAVED_ANSWER")).toInt(), 1);

    WebtoonProcessingSettings changed = loaded;
    changed.convertWebtoonsToPages = true;
    saveWebtoonProcessingSettings(changed, loaded);

    QVERIFY(stored.value(QStringLiteral("WEBTOON_SLICING"), false).toBool());
    QCOMPARE(stored.value(QStringLiteral("WEBTOON_PAGE_ASPECT")).toDouble(), 3.5);
    QCOMPARE(stored.value(QStringLiteral("WEBTOON_GAP_MODE")).toInt(), 1);
    QCOMPARE(stored.value(QStringLiteral("WEBTOON_CUT_UNSAVED_ANSWER")).toInt(), 1);
    QVERIFY(stored.value(QStringLiteral("WEBTOON_PROCESSING_AUTO_ENTER"), false).toBool());
    QCOMPARE(stored.value(QStringLiteral("WEBTOON_CUT_LINE_OVERHANG")).toInt(), 24);

    removeWebtoonProcessingKeys();
}

void ReaderPreferencesTest::clearingTheWebtoonCacheRemovesOnlyItsFiles()
{
    const QString directory = YACReader::WebtoonCache::directory();
    QVERIFY2(directory.contains("qttest"), "the webtoon cache is not isolated");
    QVERIFY(QDir().mkpath(directory));

    const QString keep = QDir(directory).filePath(QStringLiteral("keep-reader-preferences.txt"));
    const QStringList cacheFiles {
        QDir(directory).filePath(QStringLiteral("reader-preferences-cache.bin")),
        QDir(directory).filePath(QStringLiteral("reader-preferences-cache.cuts.txt")),
        QDir(directory).filePath(QStringLiteral("reader-preferences-cache.measure"))
    };
    const auto removeTestFiles = [keep, cacheFiles] {
        QFile::remove(keep);
        for (const QString &path : cacheFiles) {
            QFile::remove(path);
        }
    };
    removeTestFiles();
    const auto cleanup = qScopeGuard(removeTestFiles);

    for (const QString &path : cacheFiles) {
        QFile file(path);
        QVERIFY(file.open(QIODevice::WriteOnly));
        file.write("cache");
    }
    {
        QFile file(keep);
        QVERIFY(file.open(QIODevice::WriteOnly));
        file.write("keep");
    }

    YACReader::WebtoonCache::clear();

    QVERIFY(!QFile::exists(cacheFiles.at(0)));
    QVERIFY(!QFile::exists(cacheFiles.at(1)));
    QVERIFY(!QFile::exists(cacheFiles.at(2)));
    QVERIFY(QFile::exists(keep));

    removeTestFiles();
}

void ReaderPreferencesTest::theWebtoonCacheIsTheReadersFolderFromEitherApplication()
{
    const QString original = QCoreApplication::applicationName();
    const auto restore = qScopeGuard([&original] { QCoreApplication::setApplicationName(original); });

    QCoreApplication::setApplicationName(QStringLiteral("YACReader" YACREADER_APP_NAME_SUFFIX));
    const QString readerDirectory = YACReader::WebtoonCache::directory();
    QVERIFY2(readerDirectory.contains("qttest"), "the webtoon cache is not isolated");
    QVERIFY(QDir().mkpath(readerDirectory));

    const QString cacheFile = QDir(readerDirectory).filePath(QStringLiteral("reader-preferences-library-clear.bin"));
    const QString keepFile = QDir(readerDirectory).filePath(QStringLiteral("reader-preferences-keep.txt"));
    const auto removeFiles = [&] {
        QFile::remove(cacheFile);
        QFile::remove(keepFile);
    };
    removeFiles();
    const auto cleanup = qScopeGuard(removeFiles);
    {
        QFile file(cacheFile);
        QVERIFY(file.open(QIODevice::WriteOnly));
        file.write("cache");
    }
    {
        QFile file(keepFile);
        QVERIFY(file.open(QIODevice::WriteOnly));
        file.write("keep");
    }

    QCoreApplication::setApplicationName(QStringLiteral("YACReaderLibrary" YACREADER_APP_NAME_SUFFIX));
    QCOMPARE(YACReader::WebtoonCache::directory(), readerDirectory);
    YACReader::WebtoonCache::clear();

    QVERIFY(!QFile::exists(cacheFile));
    QVERIFY(QFile::exists(keepFile));
    removeFiles();
}

void ReaderPreferencesTest::theGeneralReaderPreferencesRoundTripAndKeepTheirDefaults()
{
    removeGeneralPreferenceKeys();

    const GeneralReaderSettings defaults = loadGeneralReaderSettings();
    QVERIFY(defaults.showTimeInInformation);
    QCOMPARE(defaults.historyPanelSide, 0);
    QVERIFY(!defaults.magnifyingGlassCircular);
    QVERIFY(defaults.magnifyingGlassRing);
    QVERIFY(defaults.magnifyingGlassEdgeEase);
    QCOMPARE(defaults.disableScrollAnimations, DefaultDisableScrollAnimations);
    QVERIFY(!defaults.doNotTurnPageOnScroll);
    QVERIFY(!defaults.useSingleScrollStepToTurnPage);
    QCOMPARE(defaults.mouseMode, 0);
    QCOMPARE(defaults.escapeKeyBehavior, 0);
    QCOMPARE(defaults.readerJumpStep, 5);
    QCOMPARE(defaults.webtoonJumpStep, 10);
    QCOMPARE(defaults.goToDefaultField, 0);

    GeneralReaderSettings saved;
    saved.showTimeInInformation = false;
    saved.historyPanelSide = 1;
    saved.magnifyingGlassCircular = true;
    saved.magnifyingGlassRing = false;
    saved.magnifyingGlassEdgeEase = false;
    saved.disableScrollAnimations = !DefaultDisableScrollAnimations;
    saved.doNotTurnPageOnScroll = true;
    saved.useSingleScrollStepToTurnPage = true;
    saved.mouseMode = 2;
    saved.escapeKeyBehavior = 1;
    saved.readerJumpStep = 12;
    saved.webtoonJumpStep = 25;
    saved.goToDefaultField = 1;
    saveGeneralReaderSettings(saved, defaults);

    const GeneralReaderSettings loaded = loadGeneralReaderSettings();
    QCOMPARE(loaded.showTimeInInformation, saved.showTimeInInformation);
    QCOMPARE(loaded.historyPanelSide, saved.historyPanelSide);
    QCOMPARE(loaded.magnifyingGlassCircular, saved.magnifyingGlassCircular);
    QCOMPARE(loaded.magnifyingGlassRing, saved.magnifyingGlassRing);
    QCOMPARE(loaded.magnifyingGlassEdgeEase, saved.magnifyingGlassEdgeEase);
    QCOMPARE(loaded.disableScrollAnimations, saved.disableScrollAnimations);
    QCOMPARE(loaded.doNotTurnPageOnScroll, saved.doNotTurnPageOnScroll);
    QCOMPARE(loaded.useSingleScrollStepToTurnPage, saved.useSingleScrollStepToTurnPage);
    QCOMPARE(loaded.mouseMode, saved.mouseMode);
    QCOMPARE(loaded.escapeKeyBehavior, saved.escapeKeyBehavior);
    QCOMPARE(loaded.readerJumpStep, saved.readerJumpStep);
    QCOMPARE(loaded.webtoonJumpStep, saved.webtoonJumpStep);
    QCOMPARE(loaded.goToDefaultField, saved.goToDefaultField);

    QSettings raw(readerSettingsFilePath(), QSettings::IniFormat);
    raw.setValue(QStringLiteral("HISTORY_PANEL_SIDE"), 7);
    raw.setValue(QStringLiteral("MOUSE_MODE"), 9);
    raw.setValue(QStringLiteral("ESCAPE_KEY_BEHAVIOR"), 7);
    raw.setValue(QStringLiteral("READER_JUMP_STEP"), 9999);
    raw.setValue(QStringLiteral("WEBTOON_JUMP_STEP"), 0);
    raw.setValue(QStringLiteral("READER_GOTO_DEFAULT_FIELD"), 5);
    raw.sync();

    GeneralReaderSettings clamped = loadGeneralReaderSettings();
    QCOMPARE(clamped.historyPanelSide, 0);
    QCOMPARE(clamped.mouseMode, 0);
    QCOMPARE(clamped.escapeKeyBehavior, 0);
    QCOMPARE(clamped.readerJumpStep, 999);
    QCOMPARE(clamped.webtoonJumpStep, 1);
    QCOMPARE(clamped.goToDefaultField, 1);

    raw.setValue(QStringLiteral("READER_JUMP_STEP"), -5);
    raw.setValue(QStringLiteral("WEBTOON_JUMP_STEP"), -3);
    raw.setValue(QStringLiteral("READER_GOTO_DEFAULT_FIELD"), -2);
    raw.sync();

    clamped = loadGeneralReaderSettings();
    QCOMPARE(clamped.readerJumpStep, 1);
    QCOMPARE(clamped.webtoonJumpStep, 1);
    QCOMPARE(clamped.goToDefaultField, 0);

    removeGeneralPreferenceKeys();
}

void ReaderPreferencesTest::savingOnlyTheChangedGeneralReaderPreferenceLeavesAnExternalWriteAlone()
{
    removeGeneralPreferenceKeys();

    GeneralReaderSettings initial;
    GeneralReaderSettings opposite;
    opposite.showTimeInInformation = false;
    opposite.historyPanelSide = 1;
    opposite.magnifyingGlassCircular = true;
    opposite.magnifyingGlassRing = false;
    opposite.magnifyingGlassEdgeEase = false;
    opposite.disableScrollAnimations = !DefaultDisableScrollAnimations;
    opposite.doNotTurnPageOnScroll = true;
    opposite.useSingleScrollStepToTurnPage = true;
    opposite.mouseMode = 2;
    opposite.escapeKeyBehavior = 1;
    opposite.readerJumpStep = 50;
    opposite.webtoonJumpStep = 50;
    opposite.goToDefaultField = 1;
    saveGeneralReaderSettings(initial, opposite);

    const GeneralReaderSettings loaded = loadGeneralReaderSettings();
    QVERIFY(loaded.showTimeInInformation);
    QCOMPARE(loaded.historyPanelSide, 0);
    QCOMPARE(loaded.mouseMode, 0);
    QCOMPARE(loaded.readerJumpStep, 5);
    QCOMPARE(loaded.webtoonJumpStep, 10);
    QCOMPARE(loaded.goToDefaultField, 0);

    QSettings external(readerSettingsFilePath(), QSettings::IniFormat);
    external.setValue(QStringLiteral("SHOW_TIME_IN_INFO"), false);
    external.setValue(QStringLiteral("HISTORY_PANEL_SIDE"), 1);
    external.setValue(QStringLiteral("MOUSE_MODE"), 2);
    external.setValue(QStringLiteral("ESCAPE_KEY_BEHAVIOR"), 1);
    external.setValue(QStringLiteral("READER_JUMP_STEP"), 25);
    external.setValue(QStringLiteral("READER_GOTO_DEFAULT_FIELD"), 1);
    external.sync();

    // A Save with no edited field writes nothing and leaves the external values.
    saveGeneralReaderSettings(loaded, loaded);
    QSettings stored(readerSettingsFilePath(), QSettings::IniFormat);
    QVERIFY(!stored.value(QStringLiteral("SHOW_TIME_IN_INFO"), true).toBool());
    QCOMPARE(stored.value(QStringLiteral("HISTORY_PANEL_SIDE")).toInt(), 1);
    QCOMPARE(stored.value(QStringLiteral("MOUSE_MODE")).toInt(), 2);
    QCOMPARE(stored.value(QStringLiteral("ESCAPE_KEY_BEHAVIOR")).toInt(), 1);
    QCOMPARE(stored.value(QStringLiteral("READER_JUMP_STEP")).toInt(), 25);
    QCOMPARE(stored.value(QStringLiteral("READER_GOTO_DEFAULT_FIELD")).toInt(), 1);

    GeneralReaderSettings changed = loaded;
    changed.magnifyingGlassCircular = true;
    saveGeneralReaderSettings(changed, loaded);

    QVERIFY(stored.value(QStringLiteral("MAG_GLASS_CIRCULAR"), false).toBool());
    QVERIFY(!stored.value(QStringLiteral("SHOW_TIME_IN_INFO"), true).toBool());
    QCOMPARE(stored.value(QStringLiteral("HISTORY_PANEL_SIDE")).toInt(), 1);
    QCOMPARE(stored.value(QStringLiteral("MOUSE_MODE")).toInt(), 2);
    QCOMPARE(stored.value(QStringLiteral("ESCAPE_KEY_BEHAVIOR")).toInt(), 1);
    QCOMPARE(stored.value(QStringLiteral("READER_JUMP_STEP")).toInt(), 25);
    QCOMPARE(stored.value(QStringLiteral("READER_GOTO_DEFAULT_FIELD")).toInt(), 1);
    QCOMPARE(stored.value(QStringLiteral("WEBTOON_JUMP_STEP")).toInt(), 10);

    removeGeneralPreferenceKeys();
}

int main(int argc, char *argv[])
{
    QStandardPaths::setTestModeEnabled(true);
    QCoreApplication application(argc, argv);
    application.setApplicationName(QStringLiteral("YACReader" YACREADER_APP_NAME_SUFFIX));
    application.setOrganizationName(QStringLiteral("YACReader"));

    ReaderPreferencesTest test;
    return QTest::qExec(&test, argc, argv);
}

#include "main.moc"

#include "reader_settings.h"

#include "yacreader_global.h"

#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QSettings>
#include <QtGlobal>

namespace YACReader::ReaderSettings {

namespace {
constexpr char EnlargeImagesKey[] = "ENLARGE_IMAGES";
constexpr char CoverAsSinglePageKey[] = "COVER_IS_SP";
constexpr char DoublePageShadowKey[] = "DOUBLE_PAGE_SHADOW";
constexpr char ScalingMethodKey[] = "SCALING_METHOD";
constexpr char SpreadJoinKey[] = "SPREAD_JOIN";
constexpr char SpreadJoinContinuousKey[] = "SPREAD_JOIN_CONTINUOUS";
constexpr char SpreadJoinSensitivityKey[] = "SPREAD_JOIN_SENSITIVITY";
constexpr char SpreadJoinMaxOverlapKey[] = "SPREAD_JOIN_MAX_OVERLAP";
constexpr char WebtoonSlicingKey[] = "WEBTOON_SLICING";
constexpr char WebtoonProcessingAutoEnterKey[] = "WEBTOON_PROCESSING_AUTO_ENTER";
constexpr char WebtoonCutSaveAndExitKey[] = "WEBTOON_CUT_SAVE_AND_EXIT";
constexpr char WebtoonCutAskUnsavedKey[] = "WEBTOON_CUT_ASK_UNSAVED";
constexpr char WebtoonCutUnsavedAnswerKey[] = "WEBTOON_CUT_UNSAVED_ANSWER";
constexpr char WebtoonCutLineOverhangKey[] = "WEBTOON_CUT_LINE_OVERHANG";
constexpr char WebtoonPageAspectKey[] = "WEBTOON_PAGE_ASPECT";
constexpr char WebtoonMinPanelAspectKey[] = "WEBTOON_MIN_PANEL_ASPECT";
constexpr char WebtoonBandDriftKey[] = "WEBTOON_BAND_DRIFT";
constexpr char WebtoonWidthToleranceKey[] = "WEBTOON_WIDTH_TOLERANCE";
constexpr char WebtoonGapModeKey[] = "WEBTOON_GAP_MODE";
constexpr char WebtoonGapMarginModeKey[] = "WEBTOON_GAP_MARGIN_MODE";
constexpr char WebtoonGapMarginPixelsKey[] = "WEBTOON_GAP_MARGIN_PIXELS";
constexpr char WebtoonGapMarginPercentKey[] = "WEBTOON_GAP_MARGIN_PERCENT";
constexpr char ShowTimeInInformationKey[] = "SHOW_TIME_IN_INFO";
constexpr char HistoryPanelSideKey[] = "HISTORY_PANEL_SIDE";
constexpr char MagnifyingGlassCircularKey[] = "MAG_GLASS_CIRCULAR";
constexpr char MagnifyingGlassRingKey[] = "MAG_GLASS_RING";
constexpr char MagnifyingGlassEdgeEaseKey[] = "MAG_GLASS_EDGE_EASE";
constexpr char DisableScrollAnimationKey[] = "DISABLE_SCROLL_ANIMATION";
constexpr char DoNotTurnPageOnScrollKey[] = "DO_NOT_TURN_PAGE_ON_SCROLL";
constexpr char UseSingleScrollStepToTurnPageKey[] = "USE_SINGLE_SCROLL_STEP_TO_TURN_PAGE";
constexpr char MouseModeKey[] = "MOUSE_MODE";
constexpr char EscapeKeyBehaviorKey[] = "ESCAPE_KEY_BEHAVIOR";
constexpr char ReaderJumpStepKey[] = "READER_JUMP_STEP";
constexpr char WebtoonJumpStepKey[] = "WEBTOON_JUMP_STEP";
constexpr char ReaderGotoDefaultFieldKey[] = "READER_GOTO_DEFAULT_FIELD";

int normalizedScalingMethod(int method)
{
    if (method < MinScalingMethod || method > MaxScalingMethod) {
        return DefaultScalingMethod;
    }
    return method;
}

int normalizedSpreadSensitivity(int sensitivity)
{
    if (sensitivity < MinSpreadSensitivity || sensitivity > MaxSpreadSensitivity) {
        return DefaultSpreadSensitivity;
    }
    return sensitivity;
}

int normalizedSpreadOverlap(int overlap)
{
    return qBound(MinSpreadOverlap, overlap, MaxSpreadOverlap);
}

int normalizedWebtoonGapMode(int mode)
{
    return mode == 1 ? 1 : DefaultWebtoonGapMode;
}

int normalizedWebtoonGapMarginMode(int mode)
{
    return mode == 1 ? 1 : DefaultWebtoonGapMarginMode;
}

WebtoonProcessingSettings normalized(const WebtoonProcessingSettings &settings)
{
    WebtoonProcessingSettings result = settings;
    result.cutLineOverhang = qBound(MinWebtoonCutLineOverhang, settings.cutLineOverhang, MaxWebtoonCutLineOverhang);
    result.pageAspectLimit = qBound(MinWebtoonPageAspect, settings.pageAspectLimit, MaxWebtoonPageAspect);
    result.minDrawingAspect = qBound(MinWebtoonMinDrawingAspect, settings.minDrawingAspect, MaxWebtoonMinDrawingAspect);
    result.emptyBandDrift = qBound(MinWebtoonBandDrift, settings.emptyBandDrift, MaxWebtoonBandDrift);
    result.pageWidthTolerance = qBound(MinWebtoonWidthTolerance, settings.pageWidthTolerance, MaxWebtoonWidthTolerance);
    result.gapMode = normalizedWebtoonGapMode(settings.gapMode);
    result.gapMarginMode = normalizedWebtoonGapMarginMode(settings.gapMarginMode);
    result.gapMarginPixels = qBound(MinWebtoonGapMarginPixels, settings.gapMarginPixels, MaxWebtoonGapMarginPixels);
    result.gapMarginPercent = qBound(MinWebtoonGapMarginPercent, settings.gapMarginPercent, MaxWebtoonGapMarginPercent);
    return result;
}

int normalizedHistoryPanelSide(int side)
{
    return side == 0 || side == 1 ? side : DefaultHistoryPanelSide;
}

int normalizedMouseMode(int mode)
{
    return mode >= MinMouseMode && mode <= MaxMouseMode ? mode : DefaultMouseMode;
}

int normalizedEscapeKeyBehavior(int behavior)
{
    return behavior == 0 || behavior == 1 ? behavior : DefaultEscapeKeyBehavior;
}

int normalizedJumpStep(int step)
{
    return qBound(MinJumpStep, step, MaxJumpStep);
}

int normalizedGoToDefaultField(int field)
{
    return qBound(MinGoToDefaultField, field, MaxGoToDefaultField);
}

GeneralReaderSettings normalized(const GeneralReaderSettings &settings)
{
    GeneralReaderSettings result = settings;
    result.historyPanelSide = normalizedHistoryPanelSide(settings.historyPanelSide);
    result.mouseMode = normalizedMouseMode(settings.mouseMode);
    result.escapeKeyBehavior = normalizedEscapeKeyBehavior(settings.escapeKeyBehavior);
    result.readerJumpStep = normalizedJumpStep(settings.readerJumpStep);
    result.webtoonJumpStep = normalizedJumpStep(settings.webtoonJumpStep);
    result.goToDefaultField = normalizedGoToDefaultField(settings.goToDefaultField);
    return result;
}

DisplaySettings normalized(const DisplaySettings &settings)
{
    DisplaySettings result = settings;
    result.scalingMethod = normalizedScalingMethod(settings.scalingMethod);
    return result;
}

SpreadJoinSettings normalized(const SpreadJoinSettings &settings)
{
    SpreadJoinSettings result = settings;
    result.sensitivity = normalizedSpreadSensitivity(settings.sensitivity);
    result.maxOverlap = normalizedSpreadOverlap(settings.maxOverlap);
    return result;
}

void ensureReaderSettingsDirectory()
{
    QDir().mkpath(QFileInfo(readerSettingsFilePath()).absolutePath());
}
} // namespace

QString readerSettingsFilePath()
{
    const QString readerAppName = QStringLiteral("YACReader" YACREADER_APP_NAME_SUFFIX);
    if (QCoreApplication::applicationName() == readerAppName) {
        return QDir(YACReader::getSettingsPath()).filePath(QStringLiteral("YACReader.ini"));
    }

    // The library process keeps its own YACReaderLibrary.ini in a sibling
    // application folder; reach the reader's folder the same way on every
    // platform instead of assuming a layout below the organization folder.
    const QString parent = QFileInfo(YACReader::getSettingsPath()).absolutePath();
    return QDir(QDir(parent).filePath(readerAppName)).filePath(QStringLiteral("YACReader.ini"));
}

DisplaySettings loadDisplaySettings()
{
    QSettings settings(readerSettingsFilePath(), QSettings::IniFormat);

    DisplaySettings result;
    result.enlargeImages = settings.value(QLatin1String(EnlargeImagesKey), result.enlargeImages).toBool();
    result.coverAsSinglePage = settings.value(QLatin1String(CoverAsSinglePageKey), result.coverAsSinglePage).toBool();
    result.doublePageShadow = settings.value(QLatin1String(DoublePageShadowKey), result.doublePageShadow).toBool();
    result.scalingMethod = normalizedScalingMethod(
            settings.value(QLatin1String(ScalingMethodKey), result.scalingMethod).toInt());
    return result;
}

void saveDisplaySettings(const DisplaySettings &settings, const DisplaySettings &baseline)
{
    const DisplaySettings current = normalized(settings);
    const DisplaySettings loaded = normalized(baseline);

    const bool enlargeChanged = current.enlargeImages != loaded.enlargeImages;
    const bool coverChanged = current.coverAsSinglePage != loaded.coverAsSinglePage;
    const bool shadowChanged = current.doublePageShadow != loaded.doublePageShadow;
    const bool scalingChanged = current.scalingMethod != loaded.scalingMethod;

    if (!enlargeChanged && !coverChanged && !shadowChanged && !scalingChanged) {
        return;
    }

    ensureReaderSettingsDirectory();
    QSettings store(readerSettingsFilePath(), QSettings::IniFormat);
    if (enlargeChanged) {
        store.setValue(QLatin1String(EnlargeImagesKey), current.enlargeImages);
    }
    if (coverChanged) {
        store.setValue(QLatin1String(CoverAsSinglePageKey), current.coverAsSinglePage);
    }
    if (shadowChanged) {
        store.setValue(QLatin1String(DoublePageShadowKey), current.doublePageShadow);
    }
    if (scalingChanged) {
        store.setValue(QLatin1String(ScalingMethodKey), current.scalingMethod);
    }
    store.sync();
}

SpreadJoinSettings loadSpreadJoinSettings()
{
    QSettings settings(readerSettingsFilePath(), QSettings::IniFormat);

    SpreadJoinSettings result;
    result.joinSpreads = settings.value(QLatin1String(SpreadJoinKey), result.joinSpreads).toBool();
    result.joinInContinuousScroll = settings.value(QLatin1String(SpreadJoinContinuousKey), result.joinInContinuousScroll).toBool();
    result.sensitivity = normalizedSpreadSensitivity(
            settings.value(QLatin1String(SpreadJoinSensitivityKey), result.sensitivity).toInt());
    result.maxOverlap = normalizedSpreadOverlap(
            settings.value(QLatin1String(SpreadJoinMaxOverlapKey), result.maxOverlap).toInt());
    return result;
}

void saveSpreadJoinSettings(const SpreadJoinSettings &settings, const SpreadJoinSettings &baseline)
{
    const SpreadJoinSettings current = normalized(settings);
    const SpreadJoinSettings loaded = normalized(baseline);

    const bool joinChanged = current.joinSpreads != loaded.joinSpreads;
    const bool continuousChanged = current.joinInContinuousScroll != loaded.joinInContinuousScroll;
    const bool sensitivityChanged = current.sensitivity != loaded.sensitivity;
    const bool overlapChanged = current.maxOverlap != loaded.maxOverlap;

    if (!joinChanged && !continuousChanged && !sensitivityChanged && !overlapChanged) {
        return;
    }

    ensureReaderSettingsDirectory();
    QSettings store(readerSettingsFilePath(), QSettings::IniFormat);
    if (joinChanged) {
        store.setValue(QLatin1String(SpreadJoinKey), current.joinSpreads);
    }
    if (continuousChanged) {
        store.setValue(QLatin1String(SpreadJoinContinuousKey), current.joinInContinuousScroll);
    }
    if (sensitivityChanged) {
        store.setValue(QLatin1String(SpreadJoinSensitivityKey), current.sensitivity);
    }
    if (overlapChanged) {
        store.setValue(QLatin1String(SpreadJoinMaxOverlapKey), current.maxOverlap);
    }
    store.sync();
}

WebtoonProcessingSettings loadWebtoonProcessingSettings()
{
    QSettings settings(readerSettingsFilePath(), QSettings::IniFormat);

    WebtoonProcessingSettings result;
    result.convertWebtoonsToPages = settings.value(QLatin1String(WebtoonSlicingKey), result.convertWebtoonsToPages).toBool();
    result.openWebtoonsInProcessingMode = settings.value(QLatin1String(WebtoonProcessingAutoEnterKey), result.openWebtoonsInProcessingMode).toBool();
    result.cutSaveAndExit = settings.value(QLatin1String(WebtoonCutSaveAndExitKey), result.cutSaveAndExit).toBool();
    result.cutAskUnsaved = settings.value(QLatin1String(WebtoonCutAskUnsavedKey), result.cutAskUnsaved).toBool();
    result.cutLineOverhang = qBound(MinWebtoonCutLineOverhang,
                                    settings.value(QLatin1String(WebtoonCutLineOverhangKey), result.cutLineOverhang).toInt(),
                                    MaxWebtoonCutLineOverhang);
    result.pageAspectLimit = qBound(MinWebtoonPageAspect,
                                    settings.value(QLatin1String(WebtoonPageAspectKey), result.pageAspectLimit).toDouble(),
                                    MaxWebtoonPageAspect);
    result.minDrawingAspect = qBound(MinWebtoonMinDrawingAspect,
                                     settings.value(QLatin1String(WebtoonMinPanelAspectKey), result.minDrawingAspect).toDouble(),
                                     MaxWebtoonMinDrawingAspect);
    result.emptyBandDrift = qBound(MinWebtoonBandDrift,
                                   settings.value(QLatin1String(WebtoonBandDriftKey), result.emptyBandDrift).toInt(),
                                   MaxWebtoonBandDrift);
    result.pageWidthTolerance = qBound(MinWebtoonWidthTolerance,
                                       settings.value(QLatin1String(WebtoonWidthToleranceKey), result.pageWidthTolerance).toInt(),
                                       MaxWebtoonWidthTolerance);
    result.gapMode = normalizedWebtoonGapMode(settings.value(QLatin1String(WebtoonGapModeKey), result.gapMode).toInt());
    result.gapMarginMode = normalizedWebtoonGapMarginMode(
            settings.value(QLatin1String(WebtoonGapMarginModeKey), result.gapMarginMode).toInt());
    result.gapMarginPixels = qBound(MinWebtoonGapMarginPixels,
                                    settings.value(QLatin1String(WebtoonGapMarginPixelsKey), result.gapMarginPixels).toInt(),
                                    MaxWebtoonGapMarginPixels);
    result.gapMarginPercent = qBound(MinWebtoonGapMarginPercent,
                                     settings.value(QLatin1String(WebtoonGapMarginPercentKey), result.gapMarginPercent).toDouble(),
                                     MaxWebtoonGapMarginPercent);
    return result;
}

void saveWebtoonProcessingSettings(const WebtoonProcessingSettings &settings, const WebtoonProcessingSettings &baseline)
{
    const WebtoonProcessingSettings current = normalized(settings);
    const WebtoonProcessingSettings loaded = normalized(baseline);

    const bool slicingChanged = current.convertWebtoonsToPages != loaded.convertWebtoonsToPages;
    const bool autoEnterChanged = current.openWebtoonsInProcessingMode != loaded.openWebtoonsInProcessingMode;
    const bool saveAndExitChanged = current.cutSaveAndExit != loaded.cutSaveAndExit;
    const bool askUnsavedChanged = current.cutAskUnsaved != loaded.cutAskUnsaved;
    const bool overhangChanged = current.cutLineOverhang != loaded.cutLineOverhang;
    const bool pageAspectChanged = current.pageAspectLimit != loaded.pageAspectLimit;
    const bool minDrawingChanged = current.minDrawingAspect != loaded.minDrawingAspect;
    const bool bandDriftChanged = current.emptyBandDrift != loaded.emptyBandDrift;
    const bool widthToleranceChanged = current.pageWidthTolerance != loaded.pageWidthTolerance;
    const bool gapModeChanged = current.gapMode != loaded.gapMode;
    const bool gapMarginModeChanged = current.gapMarginMode != loaded.gapMarginMode;
    const bool gapPixelsChanged = current.gapMarginPixels != loaded.gapMarginPixels;
    const bool gapPercentChanged = current.gapMarginPercent != loaded.gapMarginPercent;

    if (!slicingChanged && !autoEnterChanged && !saveAndExitChanged && !askUnsavedChanged && !overhangChanged &&
        !pageAspectChanged && !minDrawingChanged && !bandDriftChanged && !widthToleranceChanged && !gapModeChanged &&
        !gapMarginModeChanged && !gapPixelsChanged && !gapPercentChanged) {
        return;
    }

    ensureReaderSettingsDirectory();
    QSettings store(readerSettingsFilePath(), QSettings::IniFormat);
    if (slicingChanged) {
        store.setValue(QLatin1String(WebtoonSlicingKey), current.convertWebtoonsToPages);
    }
    if (autoEnterChanged) {
        store.setValue(QLatin1String(WebtoonProcessingAutoEnterKey), current.openWebtoonsInProcessingMode);
    }
    if (saveAndExitChanged) {
        store.setValue(QLatin1String(WebtoonCutSaveAndExitKey), current.cutSaveAndExit);
    }
    if (askUnsavedChanged) {
        store.setValue(QLatin1String(WebtoonCutAskUnsavedKey), current.cutAskUnsaved);
    }
    if (overhangChanged) {
        store.setValue(QLatin1String(WebtoonCutLineOverhangKey), current.cutLineOverhang);
    }
    if (pageAspectChanged) {
        store.setValue(QLatin1String(WebtoonPageAspectKey), current.pageAspectLimit);
    }
    if (minDrawingChanged) {
        store.setValue(QLatin1String(WebtoonMinPanelAspectKey), current.minDrawingAspect);
    }
    if (bandDriftChanged) {
        store.setValue(QLatin1String(WebtoonBandDriftKey), current.emptyBandDrift);
    }
    if (widthToleranceChanged) {
        store.setValue(QLatin1String(WebtoonWidthToleranceKey), current.pageWidthTolerance);
    }
    if (gapModeChanged) {
        store.setValue(QLatin1String(WebtoonGapModeKey), current.gapMode);
    }
    if (gapMarginModeChanged) {
        store.setValue(QLatin1String(WebtoonGapMarginModeKey), current.gapMarginMode);
    }
    if (gapPixelsChanged) {
        store.setValue(QLatin1String(WebtoonGapMarginPixelsKey), current.gapMarginPixels);
    }
    if (gapPercentChanged) {
        store.setValue(QLatin1String(WebtoonGapMarginPercentKey), current.gapMarginPercent);
    }
    store.sync();
}

bool webtoonCutUnsavedAnswerSaves()
{
    const QSettings settings(readerSettingsFilePath(), QSettings::IniFormat);
    return settings.value(QLatin1String(WebtoonCutUnsavedAnswerKey), 0).toInt() != 1;
}

WebtoonProcessingSettings withRecommendedWebtoonCuttingSettings(WebtoonProcessingSettings settings)
{
    settings.pageAspectLimit = DefaultWebtoonPageAspect;
    settings.minDrawingAspect = DefaultWebtoonMinDrawingAspect;
    settings.emptyBandDrift = DefaultWebtoonBandDrift;
    settings.pageWidthTolerance = DefaultWebtoonWidthTolerance;
    settings.gapMode = DefaultWebtoonGapMode;
    settings.gapMarginMode = DefaultWebtoonGapMarginMode;
    settings.gapMarginPixels = DefaultWebtoonGapMarginPixels;
    return settings;
}

GeneralReaderSettings loadGeneralReaderSettings()
{
    QSettings settings(readerSettingsFilePath(), QSettings::IniFormat);

    GeneralReaderSettings result;
    result.showTimeInInformation = settings.value(QLatin1String(ShowTimeInInformationKey), result.showTimeInInformation).toBool();
    result.historyPanelSide = normalizedHistoryPanelSide(
            settings.value(QLatin1String(HistoryPanelSideKey), result.historyPanelSide).toInt());
    result.magnifyingGlassCircular = settings.value(QLatin1String(MagnifyingGlassCircularKey), result.magnifyingGlassCircular).toBool();
    result.magnifyingGlassRing = settings.value(QLatin1String(MagnifyingGlassRingKey), result.magnifyingGlassRing).toBool();
    result.magnifyingGlassEdgeEase = settings.value(QLatin1String(MagnifyingGlassEdgeEaseKey), result.magnifyingGlassEdgeEase).toBool();
    result.disableScrollAnimations = settings.value(QLatin1String(DisableScrollAnimationKey), result.disableScrollAnimations).toBool();
    result.doNotTurnPageOnScroll = settings.value(QLatin1String(DoNotTurnPageOnScrollKey), result.doNotTurnPageOnScroll).toBool();
    result.useSingleScrollStepToTurnPage = settings.value(QLatin1String(UseSingleScrollStepToTurnPageKey), result.useSingleScrollStepToTurnPage).toBool();
    result.mouseMode = normalizedMouseMode(
            settings.value(QLatin1String(MouseModeKey), result.mouseMode).toInt());
    result.escapeKeyBehavior = normalizedEscapeKeyBehavior(
            settings.value(QLatin1String(EscapeKeyBehaviorKey), result.escapeKeyBehavior).toInt());
    result.readerJumpStep = normalizedJumpStep(
            settings.value(QLatin1String(ReaderJumpStepKey), result.readerJumpStep).toInt());
    result.webtoonJumpStep = normalizedJumpStep(
            settings.value(QLatin1String(WebtoonJumpStepKey), result.webtoonJumpStep).toInt());
    result.goToDefaultField = normalizedGoToDefaultField(
            settings.value(QLatin1String(ReaderGotoDefaultFieldKey), result.goToDefaultField).toInt());
    return result;
}

void saveGeneralReaderSettings(const GeneralReaderSettings &settings, const GeneralReaderSettings &baseline)
{
    const GeneralReaderSettings current = normalized(settings);
    const GeneralReaderSettings loaded = normalized(baseline);

    const bool showTimeChanged = current.showTimeInInformation != loaded.showTimeInInformation;
    const bool historySideChanged = current.historyPanelSide != loaded.historyPanelSide;
    const bool circularChanged = current.magnifyingGlassCircular != loaded.magnifyingGlassCircular;
    const bool ringChanged = current.magnifyingGlassRing != loaded.magnifyingGlassRing;
    const bool edgeEaseChanged = current.magnifyingGlassEdgeEase != loaded.magnifyingGlassEdgeEase;
    const bool disableAnimationChanged = current.disableScrollAnimations != loaded.disableScrollAnimations;
    const bool doNotTurnChanged = current.doNotTurnPageOnScroll != loaded.doNotTurnPageOnScroll;
    const bool singleStepChanged = current.useSingleScrollStepToTurnPage != loaded.useSingleScrollStepToTurnPage;
    const bool mouseModeChanged = current.mouseMode != loaded.mouseMode;
    const bool escapeChanged = current.escapeKeyBehavior != loaded.escapeKeyBehavior;
    const bool readerJumpChanged = current.readerJumpStep != loaded.readerJumpStep;
    const bool webtoonJumpChanged = current.webtoonJumpStep != loaded.webtoonJumpStep;
    const bool goToFieldChanged = current.goToDefaultField != loaded.goToDefaultField;

    if (!showTimeChanged && !historySideChanged && !circularChanged && !ringChanged && !edgeEaseChanged &&
        !disableAnimationChanged && !doNotTurnChanged && !singleStepChanged && !mouseModeChanged && !escapeChanged &&
        !readerJumpChanged && !webtoonJumpChanged && !goToFieldChanged) {
        return;
    }

    ensureReaderSettingsDirectory();
    QSettings store(readerSettingsFilePath(), QSettings::IniFormat);
    if (showTimeChanged) {
        store.setValue(QLatin1String(ShowTimeInInformationKey), current.showTimeInInformation);
    }
    if (historySideChanged) {
        store.setValue(QLatin1String(HistoryPanelSideKey), current.historyPanelSide);
    }
    if (circularChanged) {
        store.setValue(QLatin1String(MagnifyingGlassCircularKey), current.magnifyingGlassCircular);
    }
    if (ringChanged) {
        store.setValue(QLatin1String(MagnifyingGlassRingKey), current.magnifyingGlassRing);
    }
    if (edgeEaseChanged) {
        store.setValue(QLatin1String(MagnifyingGlassEdgeEaseKey), current.magnifyingGlassEdgeEase);
    }
    if (disableAnimationChanged) {
        store.setValue(QLatin1String(DisableScrollAnimationKey), current.disableScrollAnimations);
    }
    if (doNotTurnChanged) {
        store.setValue(QLatin1String(DoNotTurnPageOnScrollKey), current.doNotTurnPageOnScroll);
    }
    if (singleStepChanged) {
        store.setValue(QLatin1String(UseSingleScrollStepToTurnPageKey), current.useSingleScrollStepToTurnPage);
    }
    if (mouseModeChanged) {
        store.setValue(QLatin1String(MouseModeKey), current.mouseMode);
    }
    if (escapeChanged) {
        store.setValue(QLatin1String(EscapeKeyBehaviorKey), current.escapeKeyBehavior);
    }
    if (readerJumpChanged) {
        store.setValue(QLatin1String(ReaderJumpStepKey), current.readerJumpStep);
    }
    if (webtoonJumpChanged) {
        store.setValue(QLatin1String(WebtoonJumpStepKey), current.webtoonJumpStep);
    }
    if (goToFieldChanged) {
        store.setValue(QLatin1String(ReaderGotoDefaultFieldKey), current.goToDefaultField);
    }
    store.sync();
}

} // namespace YACReader::ReaderSettings

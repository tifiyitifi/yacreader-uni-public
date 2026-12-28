#ifndef __YACREADER_READER_SETTINGS_H
#define __YACREADER_READER_SETTINGS_H

#include <QString>

namespace YACReader::ReaderSettings {

// The basic image rules the reader keeps in YACReader.ini. ScalingMethod is
// stored as the ScaleMethod integer: 0 Nearest, 1 Bilinear, 2 Lanczos, 3 Bicubic.
struct DisplaySettings {
    bool enlargeImages = true;
    bool coverAsSinglePage = true;
    bool doublePageShadow = false;
    int scalingMethod = 2;
};

inline constexpr int MinScalingMethod = 0;
inline constexpr int MaxScalingMethod = 3;
inline constexpr int DefaultScalingMethod = 2;

// The automatic joining of page-manga spreads, stored in the same reader ini.
// Sensitivity is 0 Strict, 1 Balanced, 2 Loose; the retired 3 read as Balanced.
struct SpreadJoinSettings {
    bool joinSpreads = true;
    bool joinInContinuousScroll = true;
    int sensitivity = 1;
    int maxOverlap = 12;
};

inline constexpr int MinSpreadSensitivity = 0;
inline constexpr int MaxSpreadSensitivity = 2;
inline constexpr int DefaultSpreadSensitivity = 1;
inline constexpr int MinSpreadOverlap = 0;
inline constexpr int MaxSpreadOverlap = 50;
inline constexpr int DefaultSpreadOverlap = 12;

// The Webtoon processing options of the reader, in YACReader.ini. GapMode and
// GapMarginMode use the reader's enum values: 0 Compress / 1 Keep and
// 0 Fixed / 1 Percent. The remembered unsaved answer is not edited here.
struct WebtoonProcessingSettings {
    bool convertWebtoonsToPages = false;
    bool openWebtoonsInProcessingMode = true;
    bool cutSaveAndExit = false;
    bool cutAskUnsaved = true;
    int cutLineOverhang = 24;
    double pageAspectLimit = 2.0;
    double minDrawingAspect = 0.45;
    int emptyBandDrift = 3;
    int pageWidthTolerance = 1;
    int gapMode = 0;
    int gapMarginMode = 0;
    int gapMarginPixels = 5;
    double gapMarginPercent = 2.0;
};

inline constexpr int MinWebtoonCutLineOverhang = 0;
inline constexpr int MaxWebtoonCutLineOverhang = 200;
inline constexpr int DefaultWebtoonCutLineOverhang = 24;
inline constexpr double MinWebtoonPageAspect = 0.0;
inline constexpr double MaxWebtoonPageAspect = 4.0;
inline constexpr double DefaultWebtoonPageAspect = 2.0;
inline constexpr double MinWebtoonMinDrawingAspect = 0.0;
inline constexpr double MaxWebtoonMinDrawingAspect = 1.0;
inline constexpr double DefaultWebtoonMinDrawingAspect = 0.45;
inline constexpr int MinWebtoonBandDrift = 0;
inline constexpr int MaxWebtoonBandDrift = 64;
inline constexpr int DefaultWebtoonBandDrift = 3;
inline constexpr int MinWebtoonWidthTolerance = 0;
inline constexpr int MaxWebtoonWidthTolerance = 10;
inline constexpr int DefaultWebtoonWidthTolerance = 1;
inline constexpr int DefaultWebtoonGapMode = 0;
inline constexpr int DefaultWebtoonGapMarginMode = 0;
inline constexpr int MinWebtoonGapMarginPixels = 0;
inline constexpr int MaxWebtoonGapMarginPixels = 100;
inline constexpr int DefaultWebtoonGapMarginPixels = 5;
inline constexpr double MinWebtoonGapMarginPercent = 0.0;
inline constexpr double MaxWebtoonGapMarginPercent = 10.0;
inline constexpr double DefaultWebtoonGapMarginPercent = 2.0;

// The remaining general reader preferences, in YACReader.ini. Enum values are
// the reader's: history side 0 Left / 1 Right; mouse mode 0 Normal, 1
// LeftRightNavigation, 2 HotAreas; Escape 0 EscapeQuits, 1 EscapeCancelsMode;
// Go To field 0 Page number, 1 Relative jump.
#ifdef Q_OS_MACOS
inline constexpr bool DefaultDisableScrollAnimations = true;
#else
inline constexpr bool DefaultDisableScrollAnimations = false;
#endif

struct GeneralReaderSettings {
    bool showTimeInInformation = true;
    int historyPanelSide = 0;
    bool magnifyingGlassCircular = false;
    bool magnifyingGlassRing = true;
    bool magnifyingGlassEdgeEase = true;
    bool disableScrollAnimations = DefaultDisableScrollAnimations;
    bool doNotTurnPageOnScroll = false;
    bool useSingleScrollStepToTurnPage = false;
    int mouseMode = 0;
    int escapeKeyBehavior = 0;
    int readerJumpStep = 5;
    int webtoonJumpStep = 10;
    int goToDefaultField = 0;
};

inline constexpr int MinHistoryPanelSide = 0;
inline constexpr int MaxHistoryPanelSide = 1;
inline constexpr int DefaultHistoryPanelSide = 0;
inline constexpr int MinMouseMode = 0;
inline constexpr int MaxMouseMode = 2;
inline constexpr int DefaultMouseMode = 0;
inline constexpr int MinEscapeKeyBehavior = 0;
inline constexpr int MaxEscapeKeyBehavior = 1;
inline constexpr int DefaultEscapeKeyBehavior = 0;
inline constexpr int MinJumpStep = 1;
inline constexpr int MaxJumpStep = 999;
inline constexpr int DefaultReaderJumpStep = 5;
inline constexpr int DefaultWebtoonJumpStep = 10;
inline constexpr int MinGoToDefaultField = 0;
inline constexpr int MaxGoToDefaultField = 1;
inline constexpr int DefaultGoToDefaultField = 0;

// The reader's own YACReader.ini, from either application. The library keeps
// its own YACReaderLibrary.ini in a sibling folder.
QString readerSettingsFilePath();

DisplaySettings loadDisplaySettings();
// Writes only the values that differ from `baseline`, so a library Save does
// not overwrite a setting another process changed while the dialog was open.
void saveDisplaySettings(const DisplaySettings &settings, const DisplaySettings &baseline);

SpreadJoinSettings loadSpreadJoinSettings();
// Writes only the values that differ from `baseline`, after normalizing both
// sides, so a retired or out-of-range stored value is not rewritten by a Save
// that did not touch it.
void saveSpreadJoinSettings(const SpreadJoinSettings &settings, const SpreadJoinSettings &baseline);

WebtoonProcessingSettings loadWebtoonProcessingSettings();
// Writes only the values that differ from `baseline`, after normalizing both
// sides. The remembered unsaved answer is read-only and never written here.
void saveWebtoonProcessingSettings(const WebtoonProcessingSettings &settings, const WebtoonProcessingSettings &baseline);
// True when the remembered "Do not ask again" answer is the Save choice.
bool webtoonCutUnsavedAnswerSaves();
// Resets the seven cutting fields the reader's Restore button resets and
// leaves the other Webtoon settings, including the margin share, alone.
WebtoonProcessingSettings withRecommendedWebtoonCuttingSettings(WebtoonProcessingSettings settings);

GeneralReaderSettings loadGeneralReaderSettings();
// Writes only the values that differ from `baseline`, after normalizing both
// sides.
void saveGeneralReaderSettings(const GeneralReaderSettings &settings, const GeneralReaderSettings &baseline);

} // namespace YACReader::ReaderSettings

#endif // __YACREADER_READER_SETTINGS_H

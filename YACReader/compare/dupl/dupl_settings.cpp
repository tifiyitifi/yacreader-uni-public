#include "dupl_settings.h"

#include <QSettings>

#include <algorithm>
#include <cmath>

namespace YACReader {
namespace Compare {
namespace Dupl {

namespace {
constexpr int kSquaredSumThresholdMax = 15;
constexpr int kSsimThresholdMax = 50;
constexpr int kReducedSizeMin = 16;
constexpr int kReducedSizeMax = 128;
constexpr int kIgnoreFrameWidthMax = 12;
constexpr int kRatioResolutionMin = 8;
constexpr int kRatioResolutionMax = 128;
constexpr int kSensitivityMax = 100;
constexpr int kMaxBoxesMin = 1;
constexpr int kMaxBoxesMax = 200;
constexpr int kPenThicknessMin = 1;
constexpr int kPenThicknessMax = 20;
}

int Settings::threshold() const
{
    return algorithm == Algorithm::Ssim ? thresholdSsim : thresholdSquaredSum;
}

void Settings::setThreshold(int value)
{
    if (algorithm == Algorithm::Ssim) {
        thresholdSsim = std::clamp(value, 0, kSsimThresholdMax);
    } else {
        thresholdSquaredSum = std::clamp(value, 0, kSquaredSumThresholdMax);
    }
}

void Settings::clamp()
{
    if (algorithm != Algorithm::SquaredSum && algorithm != Algorithm::Ssim) {
        algorithm = Algorithm::SquaredSum;
    }

    thresholdSquaredSum = std::clamp(thresholdSquaredSum, 0, kSquaredSumThresholdMax);
    thresholdSsim = std::clamp(thresholdSsim, 0, kSsimThresholdMax);
    reducedImageSize = snapReducedImageSize(reducedImageSize);
    ignoreFrameWidth = std::clamp(ignoreFrameWidth, 0, kIgnoreFrameWidthMax);
    minimalImageSize = std::max(0, minimalImageSize);
    maximalImageSize = std::max(0, maximalImageSize);
    if (maximalImageSize < minimalImageSize) {
        maximalImageSize = minimalImageSize;
    }
    ratioResolution = std::clamp(ratioResolution, kRatioResolutionMin, kRatioResolutionMax);

    highlightSensitivity = std::clamp(highlightSensitivity, 0, kSensitivityMax);
    maxBoxes = std::clamp(maxBoxes, kMaxBoxesMin, kMaxBoxesMax);
    penThickness = std::clamp(penThickness, kPenThicknessMin, kPenThicknessMax);

    if (viewMode != ViewMode::Greedy && viewMode != ViewMode::Full) {
        viewMode = ViewMode::Full;
    }

    if (preset != Preset::AntiDupl && preset != Preset::Manga && preset != Preset::Custom) {
        preset = Preset::Custom;
    }
}

Settings presetSettings(Preset preset)
{
    Settings settings;

    switch (preset) {
    case Preset::Manga:
        // Two editions, scans or translations of the same pages. The lettering, the
        // decensoring and the crop move the whole-page squared difference to 8-20 on the
        // books this profile was tuned on, while SSIM keeps their shape comparable. The
        // threshold is measured, not guessed: on a 25 x 27 pair of editions the diagonal
        // pairs sit at 7-45, so 50 finds 23 of them, while four different works of the same
        // artist still pair at most one page each - the credit page every book of a circle
        // repeats. At 35 the two most retranslated pages were missing. The ratio check is off
        // because the two scans disagree on the page height.
        settings.algorithm = Algorithm::Ssim;
        settings.thresholdSsim = 50;
        settings.ratioControl = false;
        settings.preset = Preset::Manga;
        break;
    case Preset::AntiDupl:
        // Settings() is the AntiDupl profile: nothing to change.
        break;
    case Preset::Custom:
        settings.preset = Preset::Custom;
        break;
    }

    return settings;
}

bool matchesPreset(const Settings &settings, Preset preset)
{
    if (preset == Preset::Custom)
        return false;

    const Settings profile = presetSettings(preset);
    return settings.algorithm == profile.algorithm && settings.thresholdSquaredSum == profile.thresholdSquaredSum && settings.thresholdSsim == profile.thresholdSsim && settings.reducedImageSize == profile.reducedImageSize && settings.ignoreFrameWidth == profile.ignoreFrameWidth && settings.minimalImageSize == profile.minimalImageSize && settings.maximalImageSize == profile.maximalImageSize && settings.ratioControl == profile.ratioControl && settings.sizeControl == profile.sizeControl && settings.typeControl == profile.typeControl && settings.ratioResolution == profile.ratioResolution && settings.shiftSearch == profile.shiftSearch
            // Drawing the boxes is a view of pairs that are already known, like the list mode:
            // it does not make the profile custom.
            && settings.highlightSensitivity == profile.highlightSensitivity && settings.maxBoxes == profile.maxBoxes && settings.penThickness == profile.penThickness;
}

bool looksLikeTheOldAntiDuplDefaults(const Settings &settings)
{
    return settings.algorithm == Algorithm::SquaredSum && settings.thresholdSquaredSum == 5 && settings.reducedImageSize == 32 && settings.ignoreFrameWidth == 0 && settings.minimalImageSize == 64 && settings.maximalImageSize == 8196 && settings.ratioResolution == 32;
}

int Settings::ignoreFramePixels() const
{
    return ignoreFramePixelsFor(reducedImageSize, ignoreFrameWidth);
}

int snapReducedImageSize(int value)
{
    static constexpr int sizes[] = { 16, 32, 64, 128 };
    int best = sizes[0];
    int bestDistance = std::abs(value - best);
    for (int size : sizes) {
        const int distance = std::abs(value - size);
        if (distance < bestDistance) {
            best = size;
            bestDistance = distance;
        }
    }
    return std::clamp(best, kReducedSizeMin, kReducedSizeMax);
}

int ignoreFramePixelsFor(int side, int ignoreFrameWidth)
{
    if (side <= 0 || ignoreFrameWidth <= 0) {
        return 0;
    }
    // adOptions.cpp:264-266: ceil(reducedImageSize * ignoreFrameWidth / 100.0).
    return static_cast<int>(std::ceil(side * ignoreFrameWidth / 100.0));
}

bool sameDetection(const Settings &first, const Settings &second)
{
    return first.algorithm == second.algorithm && first.threshold() == second.threshold() && first.reducedImageSize == second.reducedImageSize && first.ignoreFrameWidth == second.ignoreFrameWidth && first.ratioControl == second.ratioControl && first.sizeControl == second.sizeControl && first.typeControl == second.typeControl && first.shiftSearch == second.shiftSearch;
}

void Settings::load(QSettings &settings, const Settings &defaults)
{
    algorithm = static_cast<Algorithm>(std::clamp(
            settings.value(Keys::Algorithm, static_cast<int>(defaults.algorithm)).toInt(),
            0, 1));
    thresholdSquaredSum = settings.value(Keys::ThresholdSquaredSum, defaults.thresholdSquaredSum).toInt();
    thresholdSsim = settings.value(Keys::ThresholdSsim, defaults.thresholdSsim).toInt();
    reducedImageSize = settings.value(Keys::ReducedImageSize, defaults.reducedImageSize).toInt();
    ignoreFrameWidth = settings.value(Keys::IgnoreFrameWidth, defaults.ignoreFrameWidth).toInt();
    minimalImageSize = settings.value(Keys::MinimalImageSize, defaults.minimalImageSize).toInt();
    maximalImageSize = settings.value(Keys::MaximalImageSize, defaults.maximalImageSize).toInt();
    ratioControl = settings.value(Keys::RatioControl, defaults.ratioControl).toBool();
    sizeControl = settings.value(Keys::SizeControl, defaults.sizeControl).toBool();
    typeControl = settings.value(Keys::TypeControl, defaults.typeControl).toBool();
    ratioResolution = settings.value(Keys::RatioResolution, defaults.ratioResolution).toInt();
    shiftSearch = settings.value(Keys::ShiftSearch, defaults.shiftSearch).toBool();

    // The fragment grid of the versions before the red boxes is not read: its keys are left
    // in the file, and its values have no meaning here.
    highlightEnabled = settings.value(Keys::HighlightEnabled, defaults.highlightEnabled).toBool();
    highlightSensitivity = settings.value(Keys::HighlightSensitivity, defaults.highlightSensitivity).toInt();
    maxBoxes = settings.value(Keys::MaxBoxes, defaults.maxBoxes).toInt();
    penThickness = settings.value(Keys::PenThickness, defaults.penThickness).toInt();

    viewMode = static_cast<ViewMode>(std::clamp(
            settings.value(Keys::ViewMode, static_cast<int>(defaults.viewMode)).toInt(),
            0, 1));

    preset = static_cast<Preset>(std::clamp(
            settings.value(Keys::Preset, static_cast<int>(defaults.preset)).toInt(),
            0, 2));

    clamp();

    // A profile name only describes the values it was written with: a file that names one
    // profile but carries another's values (or a hand-edited one) is custom, not a profile.
    if (preset != Preset::Custom && !matchesPreset(*this, preset)) {
        preset = Preset::Custom;
    }
}

void Settings::save(QSettings &settings) const
{
    settings.setValue(Keys::Preset, static_cast<int>(preset));
    settings.setValue(Keys::Algorithm, static_cast<int>(algorithm));
    settings.setValue(Keys::ThresholdSquaredSum, thresholdSquaredSum);
    settings.setValue(Keys::ThresholdSsim, thresholdSsim);
    settings.setValue(Keys::ReducedImageSize, reducedImageSize);
    settings.setValue(Keys::IgnoreFrameWidth, ignoreFrameWidth);
    settings.setValue(Keys::MinimalImageSize, minimalImageSize);
    settings.setValue(Keys::MaximalImageSize, maximalImageSize);
    settings.setValue(Keys::RatioControl, ratioControl);
    settings.setValue(Keys::SizeControl, sizeControl);
    settings.setValue(Keys::TypeControl, typeControl);
    settings.setValue(Keys::RatioResolution, ratioResolution);
    settings.setValue(Keys::ShiftSearch, shiftSearch);

    settings.setValue(Keys::HighlightEnabled, highlightEnabled);
    settings.setValue(Keys::HighlightSensitivity, highlightSensitivity);
    settings.setValue(Keys::MaxBoxes, maxBoxes);
    settings.setValue(Keys::PenThickness, penThickness);

    settings.setValue(Keys::ViewMode, static_cast<int>(viewMode));
}

}
}
}

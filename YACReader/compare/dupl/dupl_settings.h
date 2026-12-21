#ifndef YACREADER_COMPARE_DUPL_SETTINGS_H
#define YACREADER_COMPARE_DUPL_SETTINGS_H

class QSettings;

namespace YACReader {
namespace Compare {
namespace Dupl {

// The two comparers AntiDupl ships (adImageComparer.cpp:401-423). The squared sum is its
// default; SSIM is the alternative under the same thresholds, but on its own scale.
enum class Algorithm {
    SquaredSum = 0,
    Ssim = 1
};

// How the accepted pairs are shown. The analysis itself is the same for both: the full
// list is every accepted pair, the greedy one is that list locked to one page against one
// page, taking the closest first (see dupl_matcher).
enum class ViewMode {
    Greedy = 0,
    Full = 1
};

// The named profiles the strip offers. AntiDupl is the finder's own profile, for pages that
// are nearly the same image; Manga is the one for two editions, scans or translations of the
// same pages, where lettering and decensoring move the whole-page difference far up; Custom is
// whatever the user moved away from either of them.
enum class Preset {
    AntiDupl = 0,
    Manga = 1,
    Custom = 2
};

// The names the parameters are stored under. They live here rather than in
// common/yacreader_global_gui.h so the whole comparison feature stays in this directory.
namespace Keys {
inline constexpr const char *Preset = "COMPARE_DUPL_PRESET";
// The version of the profile layout the file was written by. It exists so the one-time
// move of the old AntiDupl defaults to Manga runs once, whatever the other keys hold.
inline constexpr const char *PresetSchema = "COMPARE_DUPL_PROFILE_SCHEMA";
inline constexpr const char *ThresholdSquaredSum = "COMPARE_DUPL_THRESHOLD_SQUARED_SUM";
inline constexpr const char *ThresholdSsim = "COMPARE_DUPL_THRESHOLD_SSIM";
inline constexpr const char *Algorithm = "COMPARE_DUPL_ALGORITHM";
inline constexpr const char *ReducedImageSize = "COMPARE_DUPL_REDUCED_SIZE";
inline constexpr const char *IgnoreFrameWidth = "COMPARE_DUPL_IGNORE_FRAME";
inline constexpr const char *MinimalImageSize = "COMPARE_DUPL_MIN_SIZE";
inline constexpr const char *MaximalImageSize = "COMPARE_DUPL_MAX_SIZE";
inline constexpr const char *RatioControl = "COMPARE_DUPL_RATIO_CONTROL";
inline constexpr const char *SizeControl = "COMPARE_DUPL_SIZE_CONTROL";
inline constexpr const char *TypeControl = "COMPARE_DUPL_TYPE_CONTROL";
inline constexpr const char *RatioResolution = "COMPARE_DUPL_RATIO_RESOLUTION";
inline constexpr const char *ShiftSearch = "COMPARE_DUPL_SHIFT_SEARCH";

inline constexpr const char *HighlightEnabled = "COMPARE_DUPL_HIGHLIGHT_ENABLED";
inline constexpr const char *HighlightSensitivity = "COMPARE_DUPL_HIGHLIGHT_SENSITIVITY";
inline constexpr const char *MaxBoxes = "COMPARE_DUPL_MAX_BOXES";
inline constexpr const char *PenThickness = "COMPARE_DUPL_PEN_THICKNESS";

inline constexpr const char *ViewMode = "COMPARE_DUPL_VIEW_MODE";

// A comparison opened from the library runs the detection on its own once both panes have
// their comic, and lands on the first pair it found. The run is silent: the panel has always
// shown the progress of a run. This is a behaviour of the window, not a detection parameter,
// so it is kept outside `Settings` and never travels to a session file.
inline constexpr const char *AutoAnalyseFromLibrary = "COMPARE_DUPL_AUTO_ANALYSE_FROM_LIBRARY";

// The width of the panel that holds the actions, the results and the settings, beside the
// pages. 0 is the right side, 1 the left.
inline constexpr const char *PanelWidth = "COMPARE_DUPL_PANEL_WIDTH";
inline constexpr const char *PanelSide = "COMPARE_DUPL_PANEL_SIDE";
}

// Every parameter of the comparison: the detection half mirrors AntiDupl's core options
// (adOptions.cpp:99-127). The difference half does not: AntiDupl's fragment similarity only
// fires on a page that is almost the same image, and it marks the fragments where one page is
// black and the other is paper while a redrawn panel passes unnoticed (see dupl_difference).
// The defaults are AntiDupl's, except highlightEnabled: AntiDupl is a duplicate finder whose
// marking is off until asked for, while here the marking is the feature.
struct Settings {
    // The profile the values belong to. `Settings()` itself is the AntiDupl profile: a new
    // install starts from presetSettings(Preset::Manga) instead, so the defaults of the
    // struct keep meaning what AntiDupl ships.
    Preset preset = Preset::AntiDupl;

    // Detection (adOptions.cpp and adConfig.h).
    Algorithm algorithm = Algorithm::SquaredSum;
    int thresholdSquaredSum = 5; // 0..15
    int thresholdSsim = 20; // 0..50
    int reducedImageSize = 32; // 16, 32, 64 or 128
    int ignoreFrameWidth = 0; // 0..12, percent of the reduced side
    // Kept at AntiDupl's values: the floating panel is permanent now, and a minimum and a
    // maximum size are preferences to set once, not values to move while looking at pages.
    int minimalImageSize = 64;
    int maximalImageSize = 8196;
    bool ratioControl = true;
    bool sizeControl = false;
    bool typeControl = false;
    int ratioResolution = 32; // 8..128
    // A page that was cropped or scanned with a different margin moves the thumbnail by a
    // pixel or two, and the direct comparison then sees a different page. When the pair is
    // only just over the threshold it is measured again at those small offsets, and the best
    // one decides. It only adds pairs: what the direct comparison accepts keeps its difference,
    // so the results of an earlier run do not move when the tolerance is on.
    bool shiftSearch = true;

    // The red boxes of the places that differ (see dupl_difference). They replaced the fragment
    // grid of AntiDupl: that one compared the grey of a cell pixel by pixel, which marked the
    // blocks where one page was black and the other paper, and nothing where the artwork had
    // been redrawn.
    bool highlightEnabled = true;
    // 0..100. Higher shows fainter differences.
    int highlightSensitivity = 60;
    // The loudest areas only; the rest is dropped instead of hiding the whole page.
    int maxBoxes = 32;
    int penThickness = 2;

    // How the pairs are shown in the panel.
    ViewMode viewMode = ViewMode::Full;

    // The threshold of the selected algorithm. The two are stored apart because they are
    // on different scales and switching one to the other must not keep a value that would
    // find nothing (CoreOptionsForm.cs:860-876 resets it for the same reason).
    int threshold() const;
    void setThreshold(int value);

    // Clamps every field to the range AntiDupl allows. Called after loading, so a settings
    // file written by hand cannot make the comparer divide by zero or run out of bounds.
    void clamp();

    // ceil(reducedImageSize * ignoreFrameWidth / 100), the pixel frame AntiDupl derives
    // from the percentage (adOptions.cpp:264-266).
    int ignoreFramePixels() const;

    void load(QSettings &settings, const Settings &defaults = Settings());
    void save(QSettings &settings) const;
};

// The values of a named profile. presetSettings(Custom) carries no values of its own: it is
// the default-constructed settings labelled custom, and the strip never writes it for the user.
Settings presetSettings(Preset preset);

// True when every field a profile owns still has the profile's value. The list view mode and
// the preset label itself are not part of a profile: showing the pairs one way or the other
// does not make the detection custom. Custom has no values, so nothing matches it.
bool matchesPreset(const Settings &settings, Preset preset);

// The profile layout the file is written with. Bump it when a stored name no longer means the
// same values; a file without it is one of the versions before the profiles existed.
// 2: a file written while the first rule was running may carry a profile's detection but not
// its red boxes; such a file is put back on the profile it evidently is.
inline constexpr int kPresetSchema = 2;

// True when the detection half still looks like the profile the versions before the profiles
// shipped: squared sum at 5, 32 px, no frame. The three gates and the red boxes are ignored on
// purpose: with squared sum 5 no pair passes anyway, so a user who only turned the ratio check
// off or moved the boxes was working around it, not tuning it.
bool looksLikeTheOldAntiDuplDefaults(const Settings &settings);

// The reduced side of the combo AntiDupl offers (CoreOptionsForm.cs:410-414). Any value is
// moved to the nearest of 16, 32, 64 and 128, because a 2x2 reduction can only halve.
int snapReducedImageSize(int value);

// ceil(side * ignoreFrameWidth / 100), the same formula for an explicit side.
int ignoreFramePixelsFor(int side, int ignoreFrameWidth);

// True when the two settings describe the same detection: the algorithm, the threshold, the
// reduced size, the ignored frame and the three shape checks. The highlight and the list
// parameters are not part of it: they only change what is drawn from pairs that are known.
bool sameDetection(const Settings &first, const Settings &second);

}
}
}

#endif // YACREADER_COMPARE_DUPL_SETTINGS_H

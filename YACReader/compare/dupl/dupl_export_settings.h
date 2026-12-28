#ifndef YACREADER_COMPARE_DUPL_EXPORT_SETTINGS_H
#define YACREADER_COMPARE_DUPL_EXPORT_SETTINGS_H

#include <QString>

class QSettings;

namespace YACReader {
namespace Compare {
namespace Dupl {

enum class ExportLayout {
    Merged = 0,
    Separate = 1
};

enum class ExportContent {
    SavedOnly = 0,
    NotDeleted = 1
};

// The three independent sets of export settings: the left pane, the right pane and the one
// archive a merged export writes. A separate export shows the first two and a merged export
// shows the third, but all three are kept whether or not they are on screen.
enum class ExportSlot {
    Left = 0,
    Right = 1,
    Merged = 2
};

struct ExportDestination {
    // Empty follows the source comic's folder (merged: the left comic's folder).
    QString directory;
    // Empty asks for the automatic name: the book's base name or both base names.
    QString fileName;
};

struct ExportPreferences {
    ExportLayout layout = ExportLayout::Merged;
    ExportContent content = ExportContent::NotDeleted;
    ExportDestination destinations[3];

    ExportDestination destination(ExportSlot slot) const { return destinations[int(slot)]; }
    ExportDestination &destination(ExportSlot slot) { return destinations[int(slot)]; }

    void load(QSettings &settings);
    void save(QSettings &settings) const;
};

// The names of the export settings in the reader's file. They live beside the duplicate
// detection keys but are kept in their own namespace so the export feature stays self-contained.
namespace ExportKeys {
inline constexpr const char *Layout = "COMPARE_DUPL_EXPORT_LAYOUT";
inline constexpr const char *Content = "COMPARE_DUPL_EXPORT_CONTENT";
inline constexpr const char *LeftDirectory = "COMPARE_DUPL_EXPORT_LEFT_DIRECTORY";
inline constexpr const char *LeftFileName = "COMPARE_DUPL_EXPORT_LEFT_FILE_NAME";
inline constexpr const char *RightDirectory = "COMPARE_DUPL_EXPORT_RIGHT_DIRECTORY";
inline constexpr const char *RightFileName = "COMPARE_DUPL_EXPORT_RIGHT_FILE_NAME";
inline constexpr const char *MergedDirectory = "COMPARE_DUPL_EXPORT_MERGED_DIRECTORY";
inline constexpr const char *MergedFileName = "COMPARE_DUPL_EXPORT_MERGED_FILE_NAME";
inline constexpr const char *PreviewLeftColumns = "COMPARE_DUPL_EXPORT_PREVIEW_LEFT_COLUMNS";
inline constexpr const char *PreviewRightColumns = "COMPARE_DUPL_EXPORT_PREVIEW_RIGHT_COLUMNS";
inline constexpr const char *PreviewThumbnailSize = "COMPARE_DUPL_EXPORT_PREVIEW_THUMBNAIL_SIZE";
}

}
}
}

#endif // YACREADER_COMPARE_DUPL_EXPORT_SETTINGS_H

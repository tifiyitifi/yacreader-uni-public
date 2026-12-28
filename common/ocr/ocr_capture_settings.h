#ifndef __YACREADER_OCR_CAPTURE_SETTINGS_H
#define __YACREADER_OCR_CAPTURE_SETTINGS_H

#include <QString>

namespace YACReader::OcrCapture {

inline constexpr int MinTextFontSize = 8;
inline constexpr int MaxTextFontSize = 28;
inline constexpr int MinPathLength = 120;
inline constexpr int MaxPathLength = 1000;
inline constexpr int DefaultPathLength = 240;

// The values the reader's Shift+S panel stores under `ocr/*`. A text size of 0
// means no explicit value was stored; the caller keeps its font default then.
struct Settings {
    QString outputDirectory;
    QString fileNameTemplate;
    QString conflictPolicy;
    QString autoConversion;
    int textFontSize = 0;
    bool exitAfterSave = false;
    bool balanceFileName = true;
    int pathLengthLimit = DefaultPathLength;
};

QString defaultFileTemplate();
QString readerSettingsFilePath();

// The default capture folder of a comic: the hidden folder of its library, or
// the shared Pictures folder for a comic outside every library.
QString defaultOutputDirectory(const QString &libraryRoot);
QString resolveOutputDirectory(const QString &chosenDirectory, const QString &libraryRoot);

Settings loadCaptureSettings();
void saveCaptureSettings(const Settings &settings);
// Writes only the fields that differ from `baseline`, so a library Save does
// not overwrite settings another process changed while the dialog was open.
void saveCaptureSettings(const Settings &settings, const Settings &baseline);

bool noteOnTurnedPage();
void saveNoteOnTurnedPage(bool enabled);

} // namespace YACReader::OcrCapture

#endif // __YACREADER_OCR_CAPTURE_SETTINGS_H

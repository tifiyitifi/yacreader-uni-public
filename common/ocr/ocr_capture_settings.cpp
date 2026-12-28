#include "ocr/ocr_capture_settings.h"

#include "reader_settings.h"
#include "yacreader_global.h"

#include <QDir>
#include <QFileInfo>
#include <QSettings>
#include <QStandardPaths>

namespace YACReader::OcrCapture {

namespace {
constexpr char TemplateKey[] = "ocr/fileNameTemplate";
constexpr char OutputDirectoryKey[] = "ocr/outputDirectory";
constexpr char ConflictPolicyKey[] = "ocr/conflictPolicy";
constexpr char AutoConversionKey[] = "ocr/autoConversion";
constexpr char TextFontSizeKey[] = "ocr/textFontSize";
constexpr char ExitAfterSaveKey[] = "ocr/exitAfterSave";
constexpr char BalanceFileNameKey[] = "ocr/balanceFileName";
constexpr char PathLengthLimitKey[] = "ocr/pathLengthLimit";
constexpr char NoteOnTurnedPageKey[] = "OCR_NOTE_ON_ROTATE";

void ensureReaderSettingsDirectory()
{
    QDir().mkpath(QFileInfo(readerSettingsFilePath()).absolutePath());
}

QString normalizedConflictPolicy(const QString &policy)
{
    if (policy == QStringLiteral("overwrite") || policy == QStringLiteral("cancel")) {
        return policy;
    }
    return QStringLiteral("rename");
}

QString normalizedAutoConversion(const QString &conversion)
{
    if (conversion == QStringLiteral("off") || conversion == QStringLiteral("traditional")) {
        return conversion;
    }
    return QStringLiteral("simplified");
}

int clampedPathLength(int value)
{
    return qBound(MinPathLength, value, MaxPathLength);
}

int clampedTextFontSize(int value)
{
    return qBound(MinTextFontSize, value, MaxTextFontSize);
}
} // namespace

QString defaultFileTemplate()
{
    return QStringLiteral("{comic}_p{page}_{text}.png");
}

QString readerSettingsFilePath()
{
    return YACReader::ReaderSettings::readerSettingsFilePath();
}

QString defaultOutputDirectory(const QString &libraryRoot)
{
    if (libraryRoot.isEmpty()) {
        return QDir(QStandardPaths::writableLocation(QStandardPaths::PicturesLocation))
                .filePath(QStringLiteral("YACReader OCR"));
    }

    const QDir root(libraryRoot);
    const bool officialOnly = root.exists(YACReader::LibraryPaths::foreignLibraryDataDirectoryName()) &&
            !root.exists(YACReader::LibraryPaths::libraryDataDirectoryName());
    return officialOnly
            ? root.filePath(QStringLiteral(".yacreader-ocr"))
            : YACReader::LibraryPaths::libraryOcrImagesPath(libraryRoot);
}

QString resolveOutputDirectory(const QString &chosenDirectory, const QString &libraryRoot)
{
    const QString chosen = chosenDirectory.trimmed();
    if (!chosen.isEmpty()) {
        return chosen;
    }
    return defaultOutputDirectory(libraryRoot);
}

Settings loadCaptureSettings()
{
    QSettings settings(readerSettingsFilePath(), QSettings::IniFormat);

    Settings result;
    result.outputDirectory = settings.value(QLatin1String(OutputDirectoryKey)).toString().trimmed();
    result.fileNameTemplate = settings.value(QLatin1String(TemplateKey)).toString().trimmed();
    if (result.fileNameTemplate.isEmpty()) {
        result.fileNameTemplate = defaultFileTemplate();
    }
    result.conflictPolicy = normalizedConflictPolicy(
            settings.value(QLatin1String(ConflictPolicyKey), QStringLiteral("rename")).toString());
    result.autoConversion = normalizedAutoConversion(
            settings.value(QLatin1String(AutoConversionKey), QStringLiteral("simplified")).toString());

    if (settings.contains(QLatin1String(TextFontSizeKey))) {
        bool ok = false;
        const int storedSize = settings.value(QLatin1String(TextFontSizeKey)).toInt(&ok);
        result.textFontSize = ok && storedSize > 0 ? clampedTextFontSize(storedSize) : 0;
    }

    result.exitAfterSave = settings.value(QLatin1String(ExitAfterSaveKey), false).toBool();
    result.balanceFileName = settings.value(QLatin1String(BalanceFileNameKey), true).toBool();

    bool limitOk = false;
    const int storedLimit = settings.value(QLatin1String(PathLengthLimitKey), DefaultPathLength).toInt(&limitOk);
    result.pathLengthLimit = clampedPathLength(limitOk ? storedLimit : DefaultPathLength);
    return result;
}

void saveCaptureSettings(const Settings &settings)
{
    ensureReaderSettingsDirectory();
    QSettings store(readerSettingsFilePath(), QSettings::IniFormat);
    store.setValue(QLatin1String(OutputDirectoryKey), settings.outputDirectory.trimmed());
    store.setValue(QLatin1String(TemplateKey), settings.fileNameTemplate.trimmed());
    store.setValue(QLatin1String(ConflictPolicyKey), normalizedConflictPolicy(settings.conflictPolicy));
    store.setValue(QLatin1String(AutoConversionKey), normalizedAutoConversion(settings.autoConversion));
    if (settings.textFontSize > 0) {
        store.setValue(QLatin1String(TextFontSizeKey), clampedTextFontSize(settings.textFontSize));
    }
    store.setValue(QLatin1String(ExitAfterSaveKey), settings.exitAfterSave);
    store.setValue(QLatin1String(BalanceFileNameKey), settings.balanceFileName);
    store.setValue(QLatin1String(PathLengthLimitKey), clampedPathLength(settings.pathLengthLimit));
    store.sync();
}

void saveCaptureSettings(const Settings &settings, const Settings &baseline)
{
    const QString outputDirectory = settings.outputDirectory.trimmed();
    const QString templatePattern = settings.fileNameTemplate.trimmed();
    const QString conflictPolicy = normalizedConflictPolicy(settings.conflictPolicy);
    const QString autoConversion = normalizedAutoConversion(settings.autoConversion);
    const int textFontSize = settings.textFontSize > 0 ? clampedTextFontSize(settings.textFontSize) : 0;
    const int pathLengthLimit = clampedPathLength(settings.pathLengthLimit);

    const QString baselineOutputDirectory = baseline.outputDirectory.trimmed();
    const QString baselineTemplate = baseline.fileNameTemplate.trimmed();
    const QString baselineConflictPolicy = normalizedConflictPolicy(baseline.conflictPolicy);
    const QString baselineAutoConversion = normalizedAutoConversion(baseline.autoConversion);
    const int baselineTextFontSize = baseline.textFontSize > 0 ? clampedTextFontSize(baseline.textFontSize) : 0;
    const int baselinePathLengthLimit = clampedPathLength(baseline.pathLengthLimit);

    const bool outputChanged = outputDirectory != baselineOutputDirectory;
    const bool templateChanged = templatePattern != baselineTemplate;
    const bool conflictChanged = conflictPolicy != baselineConflictPolicy;
    const bool conversionChanged = autoConversion != baselineAutoConversion;
    const bool fontChanged = textFontSize > 0 && textFontSize != baselineTextFontSize;
    const bool exitChanged = settings.exitAfterSave != baseline.exitAfterSave;
    const bool balanceChanged = settings.balanceFileName != baseline.balanceFileName;
    const bool limitChanged = pathLengthLimit != baselinePathLengthLimit;

    if (!outputChanged && !templateChanged && !conflictChanged && !conversionChanged &&
        !fontChanged && !exitChanged && !balanceChanged && !limitChanged) {
        return;
    }

    ensureReaderSettingsDirectory();
    QSettings store(readerSettingsFilePath(), QSettings::IniFormat);
    if (outputChanged) {
        store.setValue(QLatin1String(OutputDirectoryKey), outputDirectory);
    }
    if (templateChanged) {
        store.setValue(QLatin1String(TemplateKey), templatePattern);
    }
    if (conflictChanged) {
        store.setValue(QLatin1String(ConflictPolicyKey), conflictPolicy);
    }
    if (conversionChanged) {
        store.setValue(QLatin1String(AutoConversionKey), autoConversion);
    }
    if (fontChanged) {
        store.setValue(QLatin1String(TextFontSizeKey), textFontSize);
    }
    if (exitChanged) {
        store.setValue(QLatin1String(ExitAfterSaveKey), settings.exitAfterSave);
    }
    if (balanceChanged) {
        store.setValue(QLatin1String(BalanceFileNameKey), settings.balanceFileName);
    }
    if (limitChanged) {
        store.setValue(QLatin1String(PathLengthLimitKey), pathLengthLimit);
    }
    store.sync();
}

bool noteOnTurnedPage()
{
    QSettings settings(readerSettingsFilePath(), QSettings::IniFormat);
    return settings.value(QLatin1String(NoteOnTurnedPageKey), true).toBool();
}

void saveNoteOnTurnedPage(bool enabled)
{
    ensureReaderSettingsDirectory();
    QSettings settings(readerSettingsFilePath(), QSettings::IniFormat);
    settings.setValue(QLatin1String(NoteOnTurnedPageKey), enabled);
    settings.sync();
}

} // namespace YACReader::OcrCapture

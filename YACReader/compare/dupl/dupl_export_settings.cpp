#include "dupl_export_settings.h"

#include <QSettings>

#include <algorithm>

namespace YACReader {
namespace Compare {
namespace Dupl {

namespace {

QString readText(const QSettings &settings, const char *key)
{
    return settings.value(QString::fromLatin1(key), QString()).toString().trimmed();
}

void writeSlot(QSettings &settings, ExportSlot slot, const ExportDestination &destination,
               const char *directoryKey, const char *fileNameKey)
{
    Q_UNUSED(slot);
    settings.setValue(QString::fromLatin1(directoryKey), destination.directory);
    settings.setValue(QString::fromLatin1(fileNameKey), destination.fileName);
}

}

void ExportPreferences::load(QSettings &settings)
{
    bool layoutOk = false;
    const int storedLayout = settings.value(QString::fromLatin1(ExportKeys::Layout), int(layout)).toInt(&layoutOk);
    layout = static_cast<ExportLayout>(std::clamp(layoutOk ? storedLayout : int(ExportLayout::Merged), 0, 1));
    bool contentOk = false;
    const int storedContent = settings.value(QString::fromLatin1(ExportKeys::Content), int(content)).toInt(&contentOk);
    content = static_cast<ExportContent>(std::clamp(contentOk ? storedContent : int(ExportContent::NotDeleted), 0, 1));

    destination(ExportSlot::Left).directory = readText(settings, ExportKeys::LeftDirectory);
    destination(ExportSlot::Left).fileName = readText(settings, ExportKeys::LeftFileName);
    destination(ExportSlot::Right).directory = readText(settings, ExportKeys::RightDirectory);
    destination(ExportSlot::Right).fileName = readText(settings, ExportKeys::RightFileName);
    destination(ExportSlot::Merged).directory = readText(settings, ExportKeys::MergedDirectory);
    destination(ExportSlot::Merged).fileName = readText(settings, ExportKeys::MergedFileName);
}

void ExportPreferences::save(QSettings &settings) const
{
    settings.setValue(QString::fromLatin1(ExportKeys::Layout), int(layout));
    settings.setValue(QString::fromLatin1(ExportKeys::Content), int(content));

    writeSlot(settings, ExportSlot::Left, destination(ExportSlot::Left), ExportKeys::LeftDirectory,
              ExportKeys::LeftFileName);
    writeSlot(settings, ExportSlot::Right, destination(ExportSlot::Right), ExportKeys::RightDirectory,
              ExportKeys::RightFileName);
    writeSlot(settings, ExportSlot::Merged, destination(ExportSlot::Merged), ExportKeys::MergedDirectory,
              ExportKeys::MergedFileName);
}

}
}
}

#include "yacreader_global.h"

#include <QCoreApplication>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QLibrary>
#include <QModelIndex>
#include <QSaveFile>
#include <QSettings>

#include <cmath>

using namespace YACReader;

QString YACReader::getSettingsPath()
{
    return QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation);
}

QString YACReader::getCommonSettingsPath()
{
    // The reader, the library and the server share the delete policy, its warnings and the
    // plugin path. They share them with each other, not with an official YACReader install:
    // the folder is named after this product instead of the organization both declare. The
    // per-application folders under `getSettingsPath()` were already separate, because the
    // application name carries the suffix; this file was the one still in the shared folder.
    const auto basePath = QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation);
    return QDir(basePath).filePath(QStringLiteral("YACReader" YACREADER_APP_NAME_SUFFIX));
}

namespace {

bool copyDirectory(const QString &from, const QString &to)
{
    const QDir source(from);
    if (!source.exists())
        return false;

    bool copied = QDir().mkpath(to);
    const auto files = source.entryInfoList(QDir::Files | QDir::Hidden | QDir::System);
    for (const auto &file : files) {
        const auto destination = QDir(to).filePath(file.fileName());
        // A previous run may have stopped halfway: keep a complete file and
        // finish the rest instead of treating the folder as done. A file of
        // another size is the truncated half of a copy and is written again.
        const QFileInfo existing(destination);
        if (existing.exists()) {
            if (existing.isFile() && existing.size() == file.size())
                continue;
            if (!existing.isFile() || !QFile::remove(destination)) {
                copied = false;
                continue;
            }
        }
        copied = QFile::copy(file.absoluteFilePath(), destination) && copied;
    }
    const auto folders = source.entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot | QDir::Hidden | QDir::System);
    for (const auto &folder : folders) {
        copied = copyDirectory(folder.absoluteFilePath(), QDir(to).filePath(folder.fileName())) && copied;
    }
    return copied;
}

}

bool YACReader::copyCommonSettings(const QString &previous, const QString &current)
{
    bool copied = false;

    const auto previousSettings = QDir(previous).filePath(QStringLiteral("YACReaderCommon.ini"));
    const auto currentSettings = QDir(current).filePath(QStringLiteral("YACReaderCommon.ini"));
    if (!QFileInfo::exists(currentSettings) && QFileInfo::exists(previousSettings)) {
        QDir().mkpath(current);
        copied = QFile::copy(previousSettings, currentSettings) || copied;
    }

    const auto previousPlugins = QDir(previous).filePath(QStringLiteral("plugins"));
    const auto currentPlugins = QDir(current).filePath(QStringLiteral("plugins"));
    // `copyDirectory` keeps what is already there and copies only the missing
    // files, so a migration that stopped halfway is finished on the next start
    // instead of being hidden by the folder's existence. The marker is written
    // only once every file is there: from then on, a plugin the reader deleted
    // on purpose stays deleted instead of being copied back on every start.
    const auto migrationMarker = QDir(current).filePath(QStringLiteral("plugins-migrated"));
    if (QFileInfo::exists(previousPlugins) && !QFileInfo::exists(migrationMarker)) {
        const bool done = copyDirectory(previousPlugins, currentPlugins);
        copied = done || copied;
        if (done) {
            // The marker is written through QSaveFile, so a full disk or a crash
            // cannot leave an empty marker that would skip the repair forever.
            // A failed commit removes the marker instead of leaving it behind.
            QSaveFile marker(migrationMarker);
            const bool markerOk = marker.open(QIODevice::WriteOnly) && marker.write("1") == 1 && marker.commit();
            if (!markerOk) {
                marker.cancelWriting();
                QFile::remove(migrationMarker);
                copied = false;
            }
        }
    }

    return copied;
}

void YACReader::migrateCommonSettings()
{
    const auto basePath = QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation);
    copyCommonSettings(QDir(basePath).filePath(QStringLiteral("YACReader")), getCommonSettingsPath());
}

QString YACReader::getCommonSettingsFilePath()
{
    return QDir(getCommonSettingsPath()).filePath("YACReaderCommon.ini");
}

YACReader::DeletePreferences YACReader::deletePreferences()
{
    QSettings settings(getCommonSettingsFilePath(), QSettings::IniFormat);

    DeletePreferences preferences;
    preferences.policy = settings.value(DELETE_POLICY, static_cast<int>(DeletePolicy::Trash)).toInt() == static_cast<int>(DeletePolicy::RecycleBin)
            ? DeletePolicy::RecycleBin
            : DeletePolicy::Trash;
    return preferences;
}

void YACReader::saveDeletePreferences(const DeletePreferences &preferences)
{
    QSettings settings(getCommonSettingsFilePath(), QSettings::IniFormat);
    settings.setValue(DELETE_POLICY, static_cast<int>(preferences.policy));
    settings.sync();
}

YACReader::RandomComicPreferences YACReader::randomComicPreferences()
{
    RandomComicPreferences preferences;
    QSettings settings(getCommonSettingsFilePath(), QSettings::IniFormat);

    const int mode = settings.value(RANDOM_COMIC_MODE, static_cast<int>(preferences.mode)).toInt();
    preferences.mode = mode == static_cast<int>(RandomComicMode::Uniform)
            ? RandomComicMode::Uniform
            : RandomComicMode::Weighted;

    const auto readWeight = [&settings](const char *key, double fallback) {
        if (!settings.contains(key))
            return fallback;
        bool ok = false;
        const double value = settings.value(key).toDouble(&ok);
        // A hand-edited or older file must not turn a weight into a negative probability or
        // into a NaN that poisons the total; anything unusable falls back to the default.
        if (!ok || !std::isfinite(value) || value < 0.0)
            return fallback;
        return value;
    };

    const auto readInt = [&settings](const char *key, int fallback) {
        if (!settings.contains(key))
            return fallback;
        bool ok = false;
        const int value = settings.value(key).toInt(&ok);
        if (!ok)
            return fallback;
        return value;
    };

    preferences.unreadWeight = readWeight(RANDOM_COMIC_UNREAD_WEIGHT, preferences.unreadWeight);
    preferences.startedWeight = readWeight(RANDOM_COMIC_STARTED_WEIGHT, preferences.startedWeight);
    preferences.readWeight = readWeight(RANDOM_COMIC_READ_WEIGHT, preferences.readWeight);
    preferences.recentUpdateEnabled = settings.value(RANDOM_COMIC_RECENT_ENABLED, preferences.recentUpdateEnabled).toBool();
    const int recentDays = readInt(RANDOM_COMIC_RECENT_DAYS, preferences.recentUpdateDays);
    preferences.recentUpdateDays = recentDays > 0 ? recentDays : preferences.recentUpdateDays;
    preferences.recentUpdateMultiplier = readWeight(RANDOM_COMIC_RECENT_MULTIPLIER, preferences.recentUpdateMultiplier);
    const int historyLimit = readInt(RANDOM_COMIC_HISTORY_LIMIT, preferences.historyLimit);
    preferences.historyLimit = historyLimit >= 0 ? qMin(historyLimit, 1000000) : preferences.historyLimit;
    const double historyMin = readWeight(RANDOM_COMIC_HISTORY_MIN_MULTIPLIER, preferences.historyMinMultiplier);
    preferences.historyMinMultiplier = qBound(0.0, historyMin, 1.0);
    return preferences;
}

void YACReader::saveRandomComicPreferences(const RandomComicPreferences &preferences)
{
    QSettings settings(getCommonSettingsFilePath(), QSettings::IniFormat);
    settings.setValue(RANDOM_COMIC_MODE, static_cast<int>(preferences.mode));
    settings.setValue(RANDOM_COMIC_UNREAD_WEIGHT, preferences.unreadWeight);
    settings.setValue(RANDOM_COMIC_STARTED_WEIGHT, preferences.startedWeight);
    settings.setValue(RANDOM_COMIC_READ_WEIGHT, preferences.readWeight);
    settings.setValue(RANDOM_COMIC_RECENT_ENABLED, preferences.recentUpdateEnabled);
    settings.setValue(RANDOM_COMIC_RECENT_DAYS, preferences.recentUpdateDays);
    settings.setValue(RANDOM_COMIC_RECENT_MULTIPLIER, preferences.recentUpdateMultiplier);
    settings.setValue(RANDOM_COMIC_HISTORY_LIMIT, preferences.historyLimit);
    settings.setValue(RANDOM_COMIC_HISTORY_MIN_MULTIPLIER, preferences.historyMinMultiplier);
    settings.sync();
}

void YACReader::saveRandomComicPreferences(const RandomComicPreferences &preferences,
                                           const RandomComicPreferences &baseline)
{
    const bool modeChanged = preferences.mode != baseline.mode;
    const bool unreadChanged = preferences.unreadWeight != baseline.unreadWeight;
    const bool startedChanged = preferences.startedWeight != baseline.startedWeight;
    const bool readChanged = preferences.readWeight != baseline.readWeight;
    const bool recentEnabledChanged = preferences.recentUpdateEnabled != baseline.recentUpdateEnabled;
    const bool recentDaysChanged = preferences.recentUpdateDays != baseline.recentUpdateDays;
    const bool recentMultiplierChanged = preferences.recentUpdateMultiplier != baseline.recentUpdateMultiplier;
    const bool historyLimitChanged = preferences.historyLimit != baseline.historyLimit;
    const bool historyMinChanged = preferences.historyMinMultiplier != baseline.historyMinMultiplier;

    if (!modeChanged && !unreadChanged && !startedChanged && !readChanged && !recentEnabledChanged &&
        !recentDaysChanged && !recentMultiplierChanged && !historyLimitChanged && !historyMinChanged) {
        return;
    }

    QSettings settings(getCommonSettingsFilePath(), QSettings::IniFormat);
    if (modeChanged) {
        settings.setValue(RANDOM_COMIC_MODE, static_cast<int>(preferences.mode));
    }
    if (unreadChanged) {
        settings.setValue(RANDOM_COMIC_UNREAD_WEIGHT, preferences.unreadWeight);
    }
    if (startedChanged) {
        settings.setValue(RANDOM_COMIC_STARTED_WEIGHT, preferences.startedWeight);
    }
    if (readChanged) {
        settings.setValue(RANDOM_COMIC_READ_WEIGHT, preferences.readWeight);
    }
    if (recentEnabledChanged) {
        settings.setValue(RANDOM_COMIC_RECENT_ENABLED, preferences.recentUpdateEnabled);
    }
    if (recentDaysChanged) {
        settings.setValue(RANDOM_COMIC_RECENT_DAYS, preferences.recentUpdateDays);
    }
    if (recentMultiplierChanged) {
        settings.setValue(RANDOM_COMIC_RECENT_MULTIPLIER, preferences.recentUpdateMultiplier);
    }
    if (historyLimitChanged) {
        settings.setValue(RANDOM_COMIC_HISTORY_LIMIT, preferences.historyLimit);
    }
    if (historyMinChanged) {
        settings.setValue(RANDOM_COMIC_HISTORY_MIN_MULTIPLIER, preferences.historyMinMultiplier);
    }
    settings.sync();
}

QString YACReader::getPluginsPath()
{
    return QDir(getCommonSettingsPath()).filePath("plugins");
}

QString YACReader::getImageFormatsPluginsPath()
{
    return QDir(getPluginsPath()).filePath("imageformats");
}

void YACReader::initializeSharedPluginPaths()
{
    QDir().mkpath(getImageFormatsPluginsPath());

    const QString pluginsPath = QDir(getPluginsPath()).absolutePath();
    QCoreApplication::addLibraryPath(pluginsPath);
}

QString YACReader::colorToName(LabelColors colors)
{
    switch (colors) {
    case YRed:
        return "red";
    case YOrange:
        return "orange";
    case YYellow:
        return "yellow";
    case YGreen:
        return "green";
    case YCyan:
        return "cyan";
    case YBlue:
        return "blue";
    case YViolet:
        return "violet";
    case YPurple:
        return "purple";
    case YPink:
        return "pink";
    case YWhite:
        return "white";
    case YLight:
        return "light";
    case YDark:
        return "dark";
    }

    return "";
}

QString YACReader::labelColorToRGBString(LabelColors color)
{
    switch (color) {
    case YRed:
        return "#FD777C";

    case YOrange:
        return "#FEBF34";

    case YYellow:
        return "#F5E934";

    case YGreen:
        return "#B6E525";

    case YCyan:
        return "#9FFFDD";

    case YBlue:
        return "#82C7FF";

    case YViolet:
        return "#8286FF";

    case YPurple:
        return "#E39FFF";

    case YPink:
        return "#FF9FDD";

#ifdef Y_MAC_UI
    case YWhite:
        return "#E3E3E3";
#else
    case YWhite:
        return "#FFFFFF";
#endif
    case YLight:
        return "#C8C8C8";
    case YDark:
        return "#ABABAB";
    }

    return "";
}

QDataStream &YACReader::operator<<(QDataStream &stream, const OpenComicSource &source)
{
    stream << (quint8)source.source;
    stream << source.sourceId;
    stream << source.entryId;
    return stream;
}

QDataStream &YACReader::operator>>(QDataStream &stream, OpenComicSource &source)
{
    quint8 sourceRaw;
    stream >> sourceRaw;
    source.source = (OpenComicSource::Source)sourceRaw;
    stream >> source.sourceId;
    stream >> source.entryId;
    return stream;
}

void YACReader::iterate(const QModelIndex &index,
                        const QAbstractItemModel *model,
                        const std::function<bool(const QModelIndex &)> &iteration)
{
    if (index.isValid()) {
        auto continueIterating = iteration(index);
        if (!continueIterating) {
            return;
        }
    }
    if ((index.flags() & Qt::ItemNeverHasChildren) || !model->hasChildren(index))
        return;
    auto rows = model->rowCount(index);
    for (int i = 0; i < rows; ++i)
        iterate(model->index(i, 0, index), model, iteration);
}

QLibrary *YACReader::load7zLibrary()
{
#if defined Q_OS_UNIX && !defined Q_OS_MACOS
    // the installed library first; a build folder has the bundled one next to the executable
    for (const auto &path : { QString(LIBDIR) + "/yacreader/7z.so", QString(LIBDIR) + "/7zip/7z.so" }) {
        if (QFileInfo::exists(path))
            return new QLibrary(path);
    }
    return new QLibrary(QCoreApplication::applicationDirPath() + "/utils/7z.so");
#else
    return new QLibrary(QCoreApplication::applicationDirPath() + "/utils/7z");
#endif
}

bool YACReader::LibraryPaths::libraryRootHasContent(const QString &libraryRoot)
{
    const QDir root(libraryRoot);
    if (!root.exists())
        return false;

    QDirIterator entries(root.absolutePath(),
                         QDir::AllEntries | QDir::Hidden | QDir::System | QDir::NoDotAndDotDot | QDir::NoSymLinks);
    while (entries.hasNext()) {
        entries.next();
        if (!isLibraryDataDirectoryName(entries.fileName()))
            return true;
    }
    return false;
}

#include "webtoon_cache_storage.h"

#include "yacreader_global.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QStandardPaths>
#include <QStringList>

namespace YACReader::WebtoonCache {

namespace {

QString readerApplicationName()
{
    return QStringLiteral("YACReader" YACREADER_APP_NAME_SUFFIX);
}

// The cache belongs to the reader's application folder. The library runs under
// its own application name and CacheLocation names the library's folder, so
// replace the application component with the reader's name to reach the same
// folder the reader writes.
QString readerCacheLocation()
{
    const QString cacheLocation = QDir::cleanPath(QStandardPaths::writableLocation(QStandardPaths::CacheLocation));
    const QString readerAppName = readerApplicationName();
    const QString applicationName = QCoreApplication::applicationName();
    if (applicationName == readerAppName) {
        return cacheLocation;
    }

    // The folder may not exist yet, so walk the path as text: QDir::cdUp() checks
    // the filesystem and would stop before the application component on a clean
    // profile, then switch paths once a later call creates the folder.
    QStringList components = cacheLocation.split(QLatin1Char('/'));
    for (int index = components.size() - 1; index >= 0; --index) {
        if (components.at(index) == applicationName) {
            components[index] = readerAppName;
            return components.join(QLatin1Char('/'));
        }
    }
    return cacheLocation;
}

} // namespace

QString directory()
{
    return QDir(readerCacheLocation()).filePath(QStringLiteral("webtoon"));
}

void clear()
{
    const QDir dir(directory());
    const QFileInfoList entries = dir.entryInfoList(
            QStringList { QStringLiteral("*.bin"), QStringLiteral("*.cuts.txt"), QStringLiteral("*.measure") },
            QDir::Files);
    for (const QFileInfo &entry : entries) {
        QFile::remove(entry.absoluteFilePath());
    }
}

} // namespace YACReader::WebtoonCache

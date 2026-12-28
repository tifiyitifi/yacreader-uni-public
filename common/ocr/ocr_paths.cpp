#include "ocr_paths.h"

#include <QDir>
#include <QFileInfo>

namespace Ocr {

EnginePaths defaultEnginePaths(const QString &appDir)
{
    EnginePaths paths;
    const QDir applicationDir(appDir);
    const QDir ocrDir(applicationDir.filePath(QStringLiteral("ocr")));

    const bool bundled = QFileInfo::exists(ocrDir.filePath(QStringLiteral("RapidOCR.dll")));
    const QDir runtimeDir = bundled ? ocrDir : applicationDir;

    paths.dll = runtimeDir.filePath(QStringLiteral("RapidOCR.dll"));

    const QDir modelsDir(runtimeDir.filePath(QStringLiteral("models")));
    paths.det = modelsDir.filePath(QString::fromLatin1(DetModelFileName));
    paths.cls = modelsDir.filePath(QString::fromLatin1(ClsModelFileName));
    paths.rec = modelsDir.filePath(QString::fromLatin1(RecModelFileName));
    return paths;
}

} // namespace Ocr

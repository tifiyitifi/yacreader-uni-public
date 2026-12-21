#include "rapidocr_loader.h"

#include "rapidocr_api.h"

#include <QDir>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonParseError>

#ifdef Q_OS_WIN
#include <windows.h>
#endif

namespace Ocr {

RapidOcrLoader::RapidOcrLoader() = default;

RapidOcrLoader::~RapidOcrLoader()
{
    unload();
}

bool RapidOcrLoader::load(const QString &dllPath, QString *error)
{
    unload();

    if (dllPath.isEmpty()) {
        if (error != nullptr) {
            *error = QStringLiteral("RapidOCR.dll path is empty");
        }
        return false;
    }

#ifdef Q_OS_WIN
    const QString absolutePath = QFileInfo(dllPath).absoluteFilePath();

    // Preload the companion runtime by absolute path. A Windows installation
    // can ship an older onnxruntime.dll in System32; the loader would otherwise
    // bind RapidOCR to that one and the API version check fails.
    const QDir runtimeDir = QFileInfo(absolutePath).absoluteDir();
    const QString runtimePath = runtimeDir.filePath(QStringLiteral("onnxruntime.dll"));
    if (QFileInfo::exists(runtimePath)) {
        runtimeHandle = LoadLibraryExW(
                reinterpret_cast<LPCWSTR>(runtimePath.utf16()),
                nullptr,
                LOAD_WITH_ALTERED_SEARCH_PATH);
        if (runtimeHandle == nullptr) {
            if (error != nullptr) {
                *error = QStringLiteral("could not load %1 (Windows error %2)")
                                 .arg(runtimePath)
                                 .arg(GetLastError());
            }
            return false;
        }
    }

    HMODULE module = LoadLibraryExW(
            reinterpret_cast<LPCWSTR>(absolutePath.utf16()),
            nullptr,
            LOAD_WITH_ALTERED_SEARCH_PATH);
    if (module == nullptr) {
        if (error != nullptr) {
            *error = QStringLiteral("could not load %1 (Windows error %2)")
                             .arg(absolutePath)
                             .arg(GetLastError());
        }
        unload();
        return false;
    }

    auto function = reinterpret_cast<FromBytesFunction>(
            GetProcAddress(module, "RapidOcrFromBytes"));
    if (function == nullptr) {
        FreeLibrary(module);
        if (error != nullptr) {
            *error = QStringLiteral("%1 does not export RapidOcrFromBytes").arg(absolutePath);
        }
        unload();
        return false;
    }

    handle = module;
    fromBytes = function;
    loadedPath = absolutePath;
    return true;
#else
    if (error != nullptr) {
        *error = QStringLiteral("OCR is only available on Windows");
    }
    return false;
#endif
}

void RapidOcrLoader::unload()
{
#ifdef Q_OS_WIN
    if (handle != nullptr) {
        FreeLibrary(static_cast<HMODULE>(handle));
    }
    if (runtimeHandle != nullptr) {
        FreeLibrary(static_cast<HMODULE>(runtimeHandle));
    }
#endif
    handle = nullptr;
    runtimeHandle = nullptr;
    fromBytes = nullptr;
    loadedPath.clear();
}

bool RapidOcrLoader::isLoaded() const
{
    return fromBytes != nullptr;
}

QString RapidOcrLoader::dllPath() const
{
    return loadedPath;
}

QJsonObject RapidOcrLoader::run(const QByteArray &imageBytes, const QJsonObject &options, QString *error)
{
    if (error != nullptr) {
        error->clear();
    }
    if (fromBytes == nullptr) {
        if (error != nullptr) {
            *error = QStringLiteral("RapidOCR is not loaded");
        }
        return QJsonObject();
    }
    if (imageBytes.isEmpty()) {
        if (error != nullptr) {
            *error = QStringLiteral("image bytes are empty");
        }
        return QJsonObject();
    }

    const QByteArray optionsJson = QJsonDocument(options).toJson(QJsonDocument::Compact);
    const char *raw = fromBytes(
            reinterpret_cast<const unsigned char *>(imageBytes.constData()),
            imageBytes.size(),
            optionsJson.constData());
    if (raw == nullptr) {
        if (error != nullptr) {
            *error = QStringLiteral("RapidOCR returned no result");
        }
        return QJsonObject();
    }

    QJsonParseError parseError;
    const QJsonDocument document = QJsonDocument::fromJson(QByteArray(raw), &parseError);
    if (document.isNull()) {
        if (error != nullptr) {
            *error = QStringLiteral("could not parse RapidOCR result: %1").arg(parseError.errorString());
        }
        return QJsonObject();
    }
    return document.object();
}

} // namespace Ocr

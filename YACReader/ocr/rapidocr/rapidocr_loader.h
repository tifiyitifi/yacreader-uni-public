#ifndef RAPIDOCR_LOADER_H
#define RAPIDOCR_LOADER_H

#include <QByteArray>
#include <QJsonObject>
#include <QString>

#if defined(_WIN32)
#define YACREADER_RAPIDOCR_CALL __stdcall
#else
#define YACREADER_RAPIDOCR_CALL
#endif

namespace Ocr {

// Thin runtime wrapper around RapidOCR.dll. The DLL is loaded with
// LOAD_WITH_ALTERED_SEARCH_PATH so its companion onnxruntime.dll is found next
// to it even when the two do not sit next to the executable.
class RapidOcrLoader
{
public:
    RapidOcrLoader();
    ~RapidOcrLoader();

    RapidOcrLoader(const RapidOcrLoader &) = delete;
    RapidOcrLoader &operator=(const RapidOcrLoader &) = delete;

    bool load(const QString &dllPath, QString *error = nullptr);
    void unload();
    bool isLoaded() const;
    QString dllPath() const;

    // Runs the recognizer on encoded image bytes. Returns the parsed JSON
    // envelope ({"code":100,...,"data":[...]}). A loader or parse failure sets
    // `error`; a recognizer failure is reported through the envelope's code.
    QJsonObject run(const QByteArray &imageBytes, const QJsonObject &options, QString *error);

private:
    using FromBytesFunction = const char *(YACREADER_RAPIDOCR_CALL *)(const unsigned char *, int, const char *);

    void *handle = nullptr;
    void *runtimeHandle = nullptr;
    QString loadedPath;
    FromBytesFunction fromBytes = nullptr;
};

} // namespace Ocr

#endif // RAPIDOCR_LOADER_H

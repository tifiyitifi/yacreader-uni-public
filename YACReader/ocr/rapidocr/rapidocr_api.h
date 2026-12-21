#ifndef RAPIDOCR_API_H_
#define RAPIDOCR_API_H_

// Minimal copy of the public interface of RapidOCR-dll v1.3.0
// (https://github.com/lwtw123456/RapidOCR-dll, MIT). Only the two entry points
// YACReader uses are declared; the DLL is loaded at runtime by
// rapidocr_loader.cpp so a missing binary disables OCR instead of the app.

#ifdef _WIN32
#define RAPIDOCR_API __declspec(dllexport)
#define RAPIDOCR_CALL __stdcall
#else
#define RAPIDOCR_API
#define RAPIDOCR_CALL
#endif

#ifdef __cplusplus
extern "C" {
#endif

RAPIDOCR_API const char *RAPIDOCR_CALL RapidOcrFromPathW(
        const wchar_t *imagePath,
        const char *optionsJson) noexcept;

RAPIDOCR_API const char *RAPIDOCR_CALL RapidOcrFromBytes(
        const unsigned char *imageBytes,
        int imageBytesLength,
        const char *optionsJson) noexcept;

#ifdef __cplusplus
}
#endif

#endif // RAPIDOCR_API_H_

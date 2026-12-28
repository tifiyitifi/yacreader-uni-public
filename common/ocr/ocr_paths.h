#ifndef OCR_PATHS_H
#define OCR_PATHS_H

#include <QString>

namespace Ocr {

inline constexpr const char *DetModelFileName = "ch_PP-OCRv5_mobile_det.onnx";
inline constexpr const char *ClsModelFileName = "ch_PP-LCNet_x0_25_textline_ori_cls_mobile.onnx";
inline constexpr const char *RecModelFileName = "ch_PP-OCRv5_rec_server.onnx";

struct EnginePaths {
    QString dll;
    QString det;
    QString cls;
    QString rec;

    bool isValid() const { return !dll.isEmpty() && !det.isEmpty() && !rec.isEmpty(); }
};

// Runtime layout used by the bundled package:
//   <appDir>/ocr/RapidOCR.dll
//   <appDir>/ocr/onnxruntime.dll
//   <appDir>/ocr/models/*.onnx
// A flat layout (<appDir>/RapidOCR.dll, <appDir>/models) is accepted as a
// fallback so a hand-copied build works too.
EnginePaths defaultEnginePaths(const QString &appDir);

} // namespace Ocr

#endif // OCR_PATHS_H

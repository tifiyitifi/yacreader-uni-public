#ifndef OCR_PIPELINE_H
#define OCR_PIPELINE_H

#include "ocr_paths.h"
#include "ocr_types.h"

#include <QImage>

#include <functional>

namespace Ocr {

class RapidOcrLoader;

// Reports how many tiles of the image have been recognized. It is called once
// with `done == 0` before the first tile, then after every tile; `total` never
// changes. The caller may show it as a determinate progress bar.
using ProgressCallback = std::function<void(int done, int total)>;

// Crops `image` into tiles whose long side is at most options.maxSide, runs the
// recognizer on each tile, offsets the boxes back to `image` coordinates, drops
// duplicates from the overlap and returns the blocks in reading order.
Result runPipeline(RapidOcrLoader &loader, const EnginePaths &paths,
                   const QImage &image, const Options &options, QString *error,
                   const ProgressCallback &progress = { });

} // namespace Ocr

#endif // OCR_PIPELINE_H

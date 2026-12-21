#ifndef YACREADER_COMPARE_DUPL_FEATURE_H
#define YACREADER_COMPARE_DUPL_FEATURE_H

#include <QImage>
#include <QSize>
#include <QVector>

#include <array>

namespace YACReader {
namespace Compare {
namespace Dupl {

struct Settings;

// The thumbnail of a page the comparer works on. It is the port of AntiDupl's TPixelData
// (adPixelData.h) plus the fields of TImageData the comparison needs (adImageData.h).
//
// `main` is the side x side grayscale image, row major; `fast` is the 4x4 image built from
// it; `sum` and `sumSquare` are the exact sums SSIM needs; `pixelHash` is a hash of the
// decoded pixels, so two pages that reduce to the same thumbnail can still be told apart.
struct Feature {
    int side = 0;
    QSize sourceSize;
    QVector<quint8> main;
    std::array<quint8, 16> fast { };
    quint64 sum = 0;
    quint64 sumSquare = 0;
    quint64 pixelHash = 0;
    int ratio = 0;
    int imageType = 0;
    bool valid = false;
};

// Builds a feature the way TDataCollector::FillPixelData does (adDataCollector.cpp:139-187):
// grayscale, then a stretch to 256x256, then repeated 2x2 reduction down to the reduced side.
//
// The grayscale uses the integer weights of Simd::RgbToGray (0.299, 0.587, 0.114 on a 14
// bit scale), not QImage::Format_Grayscale8, whose weights differ in the last digits.
Feature buildFeature(const QImage &image, const Settings &settings);

// Fills `fast`, `sum`, `sumSquare` and `ratio` from `main` and `sourceSize`. Exposed so a
// test can build a Feature by hand instead of going through the resampler. `side` has to be
// set and `main` has to hold side * side bytes.
void finalizeFeature(Feature &feature, const Settings &settings);

// The size filter of TImageData::GetDefect (adImageData.cpp:133-157): a page narrower or
// shorter than the minimum, or wider or taller than the maximum, is left out of the run.
bool sizeAccepted(const QSize &size, const Settings &settings);

}
}
}

#endif // YACREADER_COMPARE_DUPL_FEATURE_H

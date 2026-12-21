#include "dupl_feature.h"

#include "dupl_settings.h"

#include <cmath>
#include <cstring>

namespace YACReader {
namespace Compare {
namespace Dupl {

namespace {

// adConfig.h: INITIAL_REDUCED_IMAGE_SIZE. AntiDupl always resizes a decoded page to this
// square first, whatever its shape, and halves it from there.
constexpr int kInitialReducedSize = 256;

// Simd::Base::BgrToGray (SimdConversion.h, SimdConst.h): 0.114, 0.587 and 0.299 on a 14
// bit scale, rounded. The result is the same integer for a gray input, so a grayscale page
// survives the conversion unchanged.
inline quint8 grayFromRgb(int r, int g, int b)
{
    return static_cast<quint8>((1868 * b + 9617 * g + 4899 * r + (1 << 13)) >> 14);
}

QImage toGray(const QImage &image)
{
    const QImage rgb = image.convertToFormat(QImage::Format_RGB32);
    if (rgb.isNull()) {
        return QImage();
    }

    QImage gray(rgb.width(), rgb.height(), QImage::Format_Grayscale8);
    for (int y = 0; y < rgb.height(); ++y) {
        const QRgb *line = reinterpret_cast<const QRgb *>(rgb.constScanLine(y));
        uchar *out = gray.scanLine(y);
        for (int x = 0; x < rgb.width(); ++x) {
            const QRgb pixel = line[x];
            out[x] = grayFromRgb(qRed(pixel), qGreen(pixel), qBlue(pixel));
        }
    }
    return gray;
}

// A bilinear resample that maps pixel centres, so a source that is already the destination
// size is copied unchanged. Simd::Resize does the same job; the exact kernel is not part of
// the comparison, the 2x2 reductions that follow are.
QImage resizeBilinear(const QImage &src, int width, int height)
{
    QImage dst(width, height, QImage::Format_Grayscale8);
    const int srcWidth = src.width();
    const int srcHeight = src.height();
    QVector<int> x0(width);
    QVector<int> x1(width);
    QVector<float> xWeight(width);
    for (int x = 0; x < width; ++x) {
        const float sample = (x + 0.5f) * srcWidth / width - 0.5f;
        int left = static_cast<int>(std::floor(sample));
        float weight = sample - left;
        if (left < 0) {
            left = 0;
            weight = 0.0f;
        }
        if (left >= srcWidth - 1) {
            left = srcWidth - 1;
            weight = 0.0f;
        }
        x0[x] = left;
        x1[x] = qMin(left + 1, srcWidth - 1);
        xWeight[x] = weight;
    }

    for (int y = 0; y < height; ++y) {
        const float sample = (y + 0.5f) * srcHeight / height - 0.5f;
        int top = static_cast<int>(std::floor(sample));
        float weight = sample - top;
        if (top < 0) {
            top = 0;
            weight = 0.0f;
        }
        if (top >= srcHeight - 1) {
            top = srcHeight - 1;
            weight = 0.0f;
        }
        const int bottom = qMin(top + 1, srcHeight - 1);

        const uchar *topLine = src.constScanLine(top);
        const uchar *bottomLine = src.constScanLine(bottom);
        uchar *out = dst.scanLine(y);
        for (int x = 0; x < width; ++x) {
            const float upper = topLine[x0[x]] + (topLine[x1[x]] - topLine[x0[x]]) * xWeight[x];
            const float lower = bottomLine[x0[x]] + (bottomLine[x1[x]] - bottomLine[x0[x]]) * xWeight[x];
            const float value = upper + (lower - upper) * weight;
            out[x] = static_cast<uchar>(qBound(0, static_cast<int>(value + 0.5f), 255));
        }
    }
    return dst;
}

// Simd::Base::ReduceGray2x2 (SimdBaseReduceGray2x2.cpp, SimdMath.h): every destination
// pixel is the average of the four source pixels with a rounding term of 2. AntiDupl uses
// this, not a resampler, for every halving down to the reduced side.
QImage reduceGray2x2(const QImage &src)
{
    const int width = src.width() / 2;
    const int height = src.height() / 2;
    QImage dst(width, height, QImage::Format_Grayscale8);
    for (int y = 0; y < height; ++y) {
        const uchar *first = src.constScanLine(2 * y);
        const uchar *second = src.constScanLine(2 * y + 1);
        uchar *out = dst.scanLine(y);
        for (int x = 0; x < width; ++x) {
            out[x] = static_cast<uchar>((first[2 * x] + first[2 * x + 1] + second[2 * x] + second[2 * x + 1] + 2) >> 2);
        }
    }
    return dst;
}

// A 64 bit hash of the decoded pixels. AntiDupl uses XXH3 over BGRA rows
// (adDataCollector.cpp:75-105); this mixes 64 bit words instead, which is far cheaper than
// a byte loop and serves the same purpose: equal hashes mean equal pixels. 0 is "unknown",
// like there.
quint64 pixelHashOf(const QImage &image)
{
    if (image.isNull() || image.width() < 1 || image.height() < 1) {
        return 0;
    }
    const QImage rgb = image.convertToFormat(QImage::Format_RGB32);
    if (rgb.isNull()) {
        return 0;
    }

    quint64 hash = 0x9E3779B97F4A7C15ULL;
    const int rowBytes = rgb.width() * 4;
    for (int y = 0; y < rgb.height(); ++y) {
        const uchar *line = rgb.constScanLine(y);
        int offset = 0;
        for (; offset + 8 <= rowBytes; offset += 8) {
            quint64 word = 0;
            std::memcpy(&word, line + offset, sizeof(word));
            hash ^= word;
            hash *= 0xBF58476D1CE4E5B9ULL;
            hash ^= hash >> 29;
        }
        if (offset < rowBytes) {
            quint64 tail = 0;
            std::memcpy(&tail, line + offset, static_cast<size_t>(rowBytes - offset));
            hash ^= tail;
            hash *= 0xBF58476D1CE4E5B9ULL;
            hash ^= hash >> 29;
        }
    }
    return hash == 0 ? 1 : hash;
}

}

Feature buildFeature(const QImage &image, const Settings &settings)
{
    Feature feature;
    feature.side = settings.reducedImageSize;
    if (image.isNull() || image.width() < 1 || image.height() < 1 || feature.side < 1) {
        return feature;
    }

    feature.sourceSize = image.size();
    feature.pixelHash = pixelHashOf(image);

    QImage reduced = resizeBilinear(toGray(image), kInitialReducedSize, kInitialReducedSize);
    if (reduced.isNull()) {
        return feature;
    }
    while (reduced.width() > feature.side && reduced.width() > 1) {
        reduced = reduceGray2x2(reduced);
    }
    if (reduced.width() != feature.side) {
        // clamped settings only produce 16, 32, 64 and 128, but a hand built one may not.
        reduced = resizeBilinear(reduced, feature.side, feature.side);
    }

    feature.main.resize(feature.side * feature.side);
    for (int y = 0; y < feature.side; ++y) {
        std::memcpy(feature.main.data() + y * feature.side, reduced.constScanLine(y),
                    static_cast<size_t>(feature.side));
    }

    finalizeFeature(feature, settings);
    feature.valid = true;
    return feature;
}

void finalizeFeature(Feature &feature, const Settings &settings)
{
    const int side = feature.side;
    if (side < 1 || feature.main.size() != side * side) {
        feature.valid = false;
        return;
    }

    const int frame = qBound(0, ignoreFramePixelsFor(side, settings.ignoreFrameWidth), (side - 1) / 2);
    // TPixelData::FillFast (adPixelData.cpp:83-104). The step is an integer division and
    // the division by the area truncates; both are part of the result AntiDupl produces.
    const int step = qMax(1, (side - 2 * frame) / 4);
    const int area = step * step;
    const int roundTerm = area / 2;
    for (int fastX = 0; fastX < 4; ++fastX) {
        for (int fastY = 0; fastY < 4; ++fastY) {
            int sum = roundTerm;
            for (int x = frame + fastX * step; x < frame + (fastX + 1) * step; ++x) {
                for (int y = frame + fastY * step; y < frame + (fastY + 1) * step; ++y) {
                    sum += feature.main[x * side + y];
                }
            }
            feature.fast[fastX * 4 + fastY] = static_cast<quint8>(sum / area);
        }
    }

    // TPixelData::FillMoments (adPixelData.cpp:71-80). TDataCollector::FillOther runs it
    // after FillFast, so the sums are over the whole thumbnail.
    quint64 sum = 0;
    quint64 sumSquare = 0;
    for (const quint8 value : feature.main) {
        sum += value;
        sumSquare += static_cast<quint64>(value) * value;
    }
    feature.sum = sum;
    feature.sumSquare = sumSquare;

    // TImageData::FillOther (adImageData.cpp:160-183). The ratio is that of the decoded
    // page, not of the square thumbnail; width and height are integer divided.
    const int resolution = settings.ratioResolution;
    const int width = feature.sourceSize.width();
    const int height = feature.sourceSize.height();
    if (width > 0 && height > 0) {
        if (width > height) {
            feature.ratio = height * resolution / width - resolution;
        } else {
            feature.ratio = resolution - width * resolution / height;
        }
    } else {
        feature.ratio = 0;
    }
}

bool sizeAccepted(const QSize &size, const Settings &settings)
{
    const int minimum = settings.minimalImageSize;
    const int maximum = settings.maximalImageSize;
    return size.width() >= minimum && size.width() <= maximum && size.height() >= minimum && size.height() <= maximum;
}

}
}
}

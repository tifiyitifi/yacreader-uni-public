#include "ocr_pipeline.h"

#include "ocr_result_layout.h"
#include "ocr_tiling.h"
#include "rapidocr/rapidocr_loader.h"

#include <QBuffer>
#include <QElapsedTimer>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonObject>

namespace Ocr {
namespace {

QByteArray encodePng(const QImage &image)
{
    QByteArray bytes;
    QBuffer buffer(&bytes);
    if (!buffer.open(QIODevice::WriteOnly)) {
        return QByteArray();
    }
    if (!image.save(&buffer, "PNG")) {
        return QByteArray();
    }
    return bytes;
}

QJsonObject buildEngineOptions(const EnginePaths &paths, const Options &options)
{
    QJsonObject engineOptions;
    engineOptions.insert(QStringLiteral("det_model_path"), paths.det);
    if (!paths.cls.isEmpty()) {
        engineOptions.insert(QStringLiteral("cls_model_path"), paths.cls);
    }
    engineOptions.insert(QStringLiteral("rec_model_path"), paths.rec);
    engineOptions.insert(QStringLiteral("use_cls"), !paths.cls.isEmpty());
    engineOptions.insert(QStringLiteral("max_side_len"), options.maxSide);
    engineOptions.insert(QStringLiteral("min_side_len"), 30);
    return engineOptions;
}

bool parseBlocks(const QJsonObject &response, qreal offsetX, qreal offsetY,
                 QVector<Block> *blocks, QString *error)
{
    const int code = response.value(QStringLiteral("code")).toInt();
    if (code != 100) {
        if (error != nullptr) {
            const QString message = response.value(QStringLiteral("message")).toString();
            *error = message.isEmpty()
                    ? QStringLiteral("RapidOCR failed with code %1").arg(code)
                    : QStringLiteral("RapidOCR failed with code %1: %2").arg(code).arg(message);
        }
        return false;
    }

    const QJsonArray data = response.value(QStringLiteral("data")).toArray();
    for (const QJsonValue &value : data) {
        const QJsonObject object = value.toObject();
        Block block;
        const QJsonArray box = object.value(QStringLiteral("box")).toArray();
        block.box.reserve(box.size());
        for (const QJsonValue &pointValue : box) {
            const QJsonArray point = pointValue.toArray();
            if (point.size() >= 2) {
                block.box.append(QPointF(point.at(0).toDouble() + offsetX,
                                         point.at(1).toDouble() + offsetY));
            }
        }
        block.text = object.value(QStringLiteral("text")).toString();
        block.score = object.value(QStringLiteral("score")).toDouble();
        if (!block.text.isEmpty() && !block.box.isEmpty()) {
            blocks->append(block);
        }
    }
    return true;
}

} // namespace

Result runPipeline(RapidOcrLoader &loader, const EnginePaths &paths,
                   const QImage &image, const Options &options, QString *error,
                   const ProgressCallback &progress)
{
    Result result;
    QElapsedTimer timer;
    timer.start();
    if (error != nullptr) {
        error->clear();
    }

    if (image.isNull()) {
        if (error != nullptr) {
            *error = QStringLiteral("image is empty");
        }
        return result;
    }
    if (!paths.isValid()) {
        if (error != nullptr) {
            *error = QStringLiteral("OCR model paths are incomplete");
        }
        return result;
    }

    const QVector<QRect> tiles = tileRects(image.size(), options.maxSide, options.overlap);
    if (progress) {
        progress(0, tiles.size());
    }
    const QJsonObject engineOptions = buildEngineOptions(paths, options);
    const bool singleTile = tiles.size() == 1;
    const QByteArray singleBytes = singleTile ? encodePng(image) : QByteArray();
    if (singleTile && singleBytes.isEmpty()) {
        if (error != nullptr) {
            *error = QStringLiteral("could not encode the selection as PNG");
        }
        return result;
    }

    QVector<Block> blocks;
    for (const QRect &rect : tiles) {
        const QImage tile = singleTile ? image : image.copy(rect);
        const QByteArray bytes = singleTile ? singleBytes : encodePng(tile);
        if (bytes.isEmpty()) {
            if (error != nullptr) {
                *error = QStringLiteral("could not encode a tile as PNG");
            }
            return result;
        }

        ++result.tiles;
        const QJsonObject response = loader.run(bytes, engineOptions, error);
        if (error != nullptr && !error->isEmpty()) {
            return result;
        }
        if (!parseBlocks(response, rect.x(), rect.y(), &blocks, error)) {
            return result;
        }
        if (progress) {
            progress(result.tiles, tiles.size());
        }
    }

    dedupeBlocks(&blocks);
    result.blocks = sortBlocks(blocks, options.direction);
    result.elapsedMs = timer.elapsed();
    result.model = QFileInfo(paths.rec).fileName();
    return result;
}

} // namespace Ocr

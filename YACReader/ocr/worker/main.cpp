#include "ocr_paths.h"
#include "ocr_pipeline.h"
#include "ocr_worker_server.h"
#include "rapidocr/rapidocr_loader.h"

#include <QCommandLineOption>
#include <QCommandLineParser>
#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QImage>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTextStream>

using namespace Ocr;

namespace {

QString toAbsoluteFile(const QString &path)
{
    return QFileInfo(path).absoluteFilePath();
}

Options optionsFromArguments(const QCommandLineParser &parser)
{
    Options options;
    const QString direction = parser.value(QStringLiteral("direction")).toLower();
    if (direction == QStringLiteral("vertical") || direction == QStringLiteral("v")) {
        options.direction = Direction::Vertical;
    } else if (direction == QStringLiteral("horizontal") || direction == QStringLiteral("h")) {
        options.direction = Direction::Horizontal;
    }

    bool ok = false;
    const int maxSide = parser.value(QStringLiteral("max-side")).toInt(&ok);
    if (ok && maxSide > 0) {
        options.maxSide = maxSide;
    }
    const int overlap = parser.value(QStringLiteral("overlap")).toInt(&ok);
    if (ok && overlap >= 0) {
        options.overlap = overlap;
    }
    return options;
}

EnginePaths pathsFromArguments(const QCommandLineParser &parser)
{
    EnginePaths paths = defaultEnginePaths(QCoreApplication::applicationDirPath());

    if (parser.isSet(QStringLiteral("dll"))) {
        paths.dll = toAbsoluteFile(parser.value(QStringLiteral("dll")));
    }
    if (parser.isSet(QStringLiteral("models"))) {
        const QDir models(parser.value(QStringLiteral("models")));
        paths.det = models.filePath(QString::fromLatin1(DetModelFileName));
        paths.cls = models.filePath(QString::fromLatin1(ClsModelFileName));
        paths.rec = models.filePath(QString::fromLatin1(RecModelFileName));
    }
    if (parser.isSet(QStringLiteral("det"))) {
        paths.det = toAbsoluteFile(parser.value(QStringLiteral("det")));
    }
    if (parser.isSet(QStringLiteral("cls"))) {
        paths.cls = toAbsoluteFile(parser.value(QStringLiteral("cls")));
    }
    if (parser.isSet(QStringLiteral("rec"))) {
        paths.rec = toAbsoluteFile(parser.value(QStringLiteral("rec")));
    }
    return paths;
}

int reportError(const QString &message)
{
    QTextStream(stderr) << "yacreader-ocr: " << message << '\n';
    return 1;
}

QJsonObject blocksToJson(const QVector<Block> &blocks)
{
    QJsonArray array;
    for (const Block &block : blocks) {
        QJsonObject object;
        object.insert(QStringLiteral("text"), block.text);
        object.insert(QStringLiteral("score"), block.score);
        QJsonArray box;
        for (const QPointF &point : block.box) {
            box.append(QJsonArray({ qRound(point.x()), qRound(point.y()) }));
        }
        object.insert(QStringLiteral("box"), box);
        array.append(object);
    }
    QJsonObject result;
    result.insert(QStringLiteral("blocks"), array);
    return result;
}

} // namespace

int main(int argc, char *argv[])
{
    QCoreApplication application(argc, argv);
    QCoreApplication::setApplicationName(QStringLiteral("yacreader-ocr"));
    QCoreApplication::setApplicationVersion(QStringLiteral("1"));

    QCommandLineParser parser;
    parser.setApplicationDescription(QStringLiteral("YACReader OCR worker"));
    parser.addHelpOption();
    parser.addVersionOption();

    const QCommandLineOption serverOption(
            { QStringLiteral("s"), QStringLiteral("server") },
            QStringLiteral("Listen on a QLocalServer name until the parent closes the pipe."),
            QStringLiteral("name"));
    const QCommandLineOption imageOption(
            { QStringLiteral("i"), QStringLiteral("image") },
            QStringLiteral("Recognize one image and exit."),
            QStringLiteral("path"));
    const QCommandLineOption jsonOption(
            { QStringLiteral("o"), QStringLiteral("json") },
            QStringLiteral("Write the one-shot result to a file instead of stdout."),
            QStringLiteral("path"));
    const QCommandLineOption dllOption(
            QStringLiteral("dll"),
            QStringLiteral("Path to RapidOCR.dll."),
            QStringLiteral("path"));
    const QCommandLineOption modelsOption(
            QStringLiteral("models"),
            QStringLiteral("Directory containing the det/cls/rec ONNX files."),
            QStringLiteral("path"));
    const QCommandLineOption detOption(
            QStringLiteral("det"),
            QStringLiteral("Detection model path."),
            QStringLiteral("path"));
    const QCommandLineOption clsOption(
            QStringLiteral("cls"),
            QStringLiteral("Text-line orientation model path."),
            QStringLiteral("path"));
    const QCommandLineOption noClsOption(
            QStringLiteral("no-cls"),
            QStringLiteral("Run without the optional text-line orientation model."));
    const QCommandLineOption recOption(
            QStringLiteral("rec"),
            QStringLiteral("Recognizer model path."),
            QStringLiteral("path"));
    const QCommandLineOption directionOption(
            QStringLiteral("direction"),
            QStringLiteral("Reading order: auto, horizontal or vertical."),
            QStringLiteral("direction"),
            QStringLiteral("auto"));
    const QCommandLineOption maxSideOption(
            QStringLiteral("max-side"),
            QStringLiteral("Maximum tile side in pixels (RapidOCR caps at 2000)."),
            QStringLiteral("pixels"),
            QStringLiteral("2000"));
    const QCommandLineOption overlapOption(
            QStringLiteral("overlap"),
            QStringLiteral("Overlap between neighbouring tiles in pixels."),
            QStringLiteral("pixels"),
            QStringLiteral("100"));

    parser.addOptions({ serverOption, imageOption, jsonOption, dllOption, modelsOption,
                        detOption, clsOption, noClsOption, recOption, directionOption, maxSideOption, overlapOption });
    parser.process(application);

    EnginePaths paths = pathsFromArguments(parser);
    if (parser.isSet(noClsOption)) {
        paths.cls.clear();
    }
    const Options options = optionsFromArguments(parser);

    if (parser.isSet(serverOption)) {
        WorkerServer server(paths, options);
        QString error;
        if (!server.listen(parser.value(serverOption), &error)) {
            return reportError(error);
        }
        QTextStream output(stdout);
        output << "READY\n";
        output.flush();
        return application.exec();
    }

    if (!parser.isSet(imageOption)) {
        parser.showHelp(1);
        return 1;
    }

    RapidOcrLoader loader;
    QString error;
    if (!loader.load(paths.dll, &error)) {
        return reportError(error);
    }

    const QImage image(parser.value(imageOption));
    if (image.isNull()) {
        return reportError(QStringLiteral("could not read image '%1'").arg(parser.value(imageOption)));
    }

    const Result result = runPipeline(loader, paths, image, options, &error);
    if (!error.isEmpty()) {
        return reportError(error);
    }

    QJsonObject output = blocksToJson(result.blocks);
    output.insert(QStringLiteral("ok"), true);
    output.insert(QStringLiteral("tiles"), result.tiles);
    output.insert(QStringLiteral("elapsedMs"), result.elapsedMs);
    output.insert(QStringLiteral("model"), result.model);

    const QByteArray json = QJsonDocument(output).toJson(QJsonDocument::Indented);
    if (parser.isSet(jsonOption)) {
        QFile file(parser.value(jsonOption));
        if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
            return reportError(QStringLiteral("could not write '%1'").arg(parser.value(jsonOption)));
        }
        file.write(json);
    } else {
        QTextStream output(stdout);
        output << QString::fromUtf8(json);
        output.flush();
    }
    return 0;
}

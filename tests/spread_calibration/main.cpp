// spread-join: local calibration for the seam thresholds.
//
// Usage: spread_calibration <folder-of-pages>
//
// For every adjacent pair of pages it prints one CSV row per sensitivity
// level, so the thresholds can be tuned against real books without opening
// the reader. The folder is one page per file; the reader's own archives can
// be extracted with 7z first. Without arguments it prints this help and exits
// 0: the tool is local only and is not a test.

#include "qnaturalsorting.h"
#include "spread_join/spread_detector.h"

#include <QDir>
#include <QFileInfo>
#include <QGuiApplication>
#include <QImage>
#include <QImageReader>
#include <QTextStream>

#include <algorithm>

int main(int argc, char *argv[])
{
    QGuiApplication app(argc, argv);

    QTextStream out(stdout);

    if (argc < 2) {
        out << "Usage: spread_calibration <folder-of-pages>\n";
        out << "Prints per adjacent pair and per sensitivity level:\n";
        out << "index,fileA,fileB,level,continuous,score,seam,ratio,gradCorr,repeatA,repeatB,trimA,trimB,overlap,side,aHasContent,bHasContent\n";
        return 0;
    }

    const QString folder = QString::fromLocal8Bit(argv[1]);
    QFileInfoList entries = QDir(folder).entryInfoList(QStringList { "*.jpg", "*.jpeg", "*.png", "*.tif", "*.tiff", "*.webp" }, QDir::Files);
    // The reader sorts page names the way a person reads them (1, 2, ..., 10),
    // not the way QDir::Name does (1, 10, 11, ..., 2). A calibration run has to
    // see the same pairs the reader sees.
    std::sort(entries.begin(), entries.end(), naturalSortLessThanCIFileInfo);
    if (entries.isEmpty()) {
        out << "No pages in " << folder << '\n';
        return 0;
    }

    out << "index,fileA,fileB,level,continuous,score,seam,ratio,gradCorr,repeatA,repeatB,trimA,trimB,overlap,side,aHasContent,bHasContent\n";

    const struct {
        SpreadJoin::Sensitivity level;
        const char *name;
    } levels[] = {
        { SpreadJoin::Sensitivity::Strict, "strict" },
        { SpreadJoin::Sensitivity::Balanced, "balanced" },
        { SpreadJoin::Sensitivity::Loose, "loose" },
    };

    const auto decode = [](const QString &path, QImage &image, QSize &storedSize) {
        QImageReader reader(path);
        reader.setAutoTransform(false);
        storedSize = reader.size();
        image = reader.read();
        if (!image.isNull() && storedSize.isEmpty()) {
            storedSize = image.size();
        }
        return !image.isNull();
    };

    QImage previous;
    QSize previousSize;
    QString previousName;
    for (int index = 0; index < entries.size(); ++index) {
        QImage image;
        QSize storedSize;
        if (!decode(entries.at(index).absoluteFilePath(), image, storedSize)) {
            previous = QImage();
            continue;
        }
        if (!previous.isNull()) {
            for (const auto &entry : levels) {
                const SpreadJoin::DetectorParams params = SpreadJoin::detectorParamsForSensitivity(entry.level, 0.12);
                const SpreadJoin::SpreadAnalysis result = SpreadJoin::analyzeHorizontalSeam(previous, image, previousSize, storedSize, params);
                out << index - 1 << ',' << previousName << ',' << entries.at(index).fileName() << ',' << entry.name << ','
                    << (result.continuous ? 1 : 0) << ',' << result.score << ',' << result.seamDifference << ',' << result.ratio << ','
                    << result.gradientCorrelation << ',' << result.repeatA << ',' << result.repeatB << ',' << result.trimA << ','
                    << result.trimB << ',' << result.overlap << ',' << static_cast<int>(result.seamSide) << ','
                    << (result.aHasContent ? 1 : 0) << ',' << (result.bHasContent ? 1 : 0) << '\n';
            }
        }
        previous = image;
        previousSize = storedSize;
        previousName = entries.at(index).fileName();
    }

    return 0;
}

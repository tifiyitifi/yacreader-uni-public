// Model catalog, language resolution and user-model bookkeeping.
#include "ocr/ocr_capture_settings.h"
#include "ocr_models.h"
#include "yacreader_global.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSettings>
#include <QStandardPaths>
#include <QTemporaryFile>
#include <QtTest>

using namespace Ocr;

class OcrModelsTest : public QObject
{
    Q_OBJECT

private slots:
    void initTestCase();
    void cleanupTestCase();
    void catalogResolvesTheBundledDefaults();
    void languageFallsBackToChinese();
    void installedUserModelCanBeSelectedAndDeleted();
    void aFailedManifestWriteKeepsTheReplacedModel();
};

void OcrModelsTest::initTestCase()
{
    // The user part of the catalog lives beside the reader's settings file, so
    // the test has to stay in the test location and clean what it installs.
    QVERIFY2(YACReader::OcrCapture::readerSettingsFilePath().contains("qttest"),
             "the model store is not isolated from the real reader settings");
}

void OcrModelsTest::cleanupTestCase()
{
    const QString readerIni = YACReader::OcrCapture::readerSettingsFilePath();
    if (!readerIni.contains("qttest")) {
        qWarning() << "refusing to clean OCR models outside the test location:" << readerIni;
        return;
    }

    QSettings settings(readerIni, QSettings::IniFormat);
    settings.beginGroup(QStringLiteral("ocr/models"));
    for (const QString &key : settings.allKeys()) {
        settings.remove(key);
    }
    settings.endGroup();
    settings.sync();

    const QDir dataDir(QFileInfo(readerIni).absolutePath());
    QFile::remove(dataDir.filePath(QStringLiteral("ocr-models.json")));
    QDir(dataDir.filePath(QStringLiteral("ocr-models"))).removeRecursively();
}

void OcrModelsTest::catalogResolvesTheBundledDefaults()
{
    const QString ocrDir = QDir(QCoreApplication::applicationDirPath()).filePath(QStringLiteral("ocr"));
    if (!QFileInfo::exists(ocrDir + QStringLiteral("/manifest.json"))) {
        QSKIP("the OCR runtime was not built next to the test");
    }

    ModelStore store;
    QVERIFY(store.models().size() >= 3);
    QVERIFY(store.isUsable());
    QVERIFY(store.unavailableReason().isEmpty());

    const EnginePaths paths = store.enginePaths(QStringLiteral("auto"));
    QVERIFY(paths.isValid());
    QVERIFY(QFileInfo::exists(paths.dll));
    QVERIFY(QFileInfo::exists(paths.det));
    QVERIFY(QFileInfo::exists(paths.rec));
}

void OcrModelsTest::languageFallsBackToChinese()
{
    const QString ocrDir = QDir(QCoreApplication::applicationDirPath()).filePath(QStringLiteral("ocr"));
    if (!QFileInfo::exists(ocrDir + QStringLiteral("/manifest.json"))) {
        QSKIP("the OCR runtime was not built next to the test");
    }

    ModelStore store;
    const EnginePaths chinese = store.enginePaths(QStringLiteral("zh"));
    const EnginePaths japanese = store.enginePaths(QStringLiteral("ja"));
    const EnginePaths english = store.enginePaths(QStringLiteral("en"));
    QVERIFY(chinese.isValid());
    QVERIFY(japanese.isValid());
    QVERIFY(english.isValid());
    QCOMPARE(japanese.rec, chinese.rec);
    QCOMPARE(english.rec, chinese.rec);
}

void OcrModelsTest::installedUserModelCanBeSelectedAndDeleted()
{
    const QString ocrDir = QDir(QCoreApplication::applicationDirPath()).filePath(QStringLiteral("ocr"));
    if (!QFileInfo::exists(ocrDir + QStringLiteral("/manifest.json"))) {
        QSKIP("the OCR runtime was not built next to the test");
    }

    QTemporaryFile source;
    QVERIFY(source.open());
    source.write("not a real model");
    source.flush();

    ModelStore store;
    QString error;
    const QString id = QStringLiteral("test_user_rec_en");
    QVERIFY2(store.installUserModel(source.fileName(), id, QStringLiteral("rec"),
                                    QStringLiteral("en"), QString(), 0, QString(), &error),
             qPrintable(error));
    const ModelInfo *installed = store.find(id);
    QVERIFY(installed != nullptr);
    QVERIFY(installed->available);
    QVERIFY(!installed->bundled);

    QVERIFY(store.setActiveRecForLanguage(QStringLiteral("en"), id));
    QCOMPARE(store.enginePaths(QStringLiteral("en")).rec, installed->absolutePath);

    QVERIFY2(store.deleteModel(id, &error), qPrintable(error));
    QVERIFY(store.find(id) == nullptr);
}

void OcrModelsTest::aFailedManifestWriteKeepsTheReplacedModel()
{
    QTemporaryFile first;
    QVERIFY(first.open());
    first.write("first model");
    first.flush();

    ModelStore store;
    QString error;
    const QString id = QStringLiteral("test_user_rec_failure");
    QVERIFY2(store.installUserModel(first.fileName(), id, QStringLiteral("rec"),
                                    QStringLiteral("en"), QString(), 0, QString(), &error),
             qPrintable(error));
    const ModelInfo *installed = store.find(id);
    QVERIFY(installed != nullptr);
    const QString firstPath = installed->absolutePath;
    QVERIFY(QFileInfo::exists(firstPath));

    // A directory where the manifest should be makes the atomic save fail. The
    // install must not remove the model the manifest still names.
    QVERIFY(QFile::remove(store.userManifestPath()));
    QVERIFY(QDir().mkpath(store.userManifestPath()));

    QTemporaryFile second;
    QVERIFY(second.open());
    second.write("second model");
    second.flush();
    error.clear();
    QVERIFY(!store.installUserModel(second.fileName(), id, QStringLiteral("rec"),
                                    QStringLiteral("en"), QString(), 0, QString(), &error));
    QVERIFY(!error.isEmpty());
    QVERIFY(QFileInfo::exists(firstPath));

    // A failed save must leave the catalog as the manifest still names it: a
    // later successful save for another model must not drop the replaced one.
    QVERIFY(QDir().rmdir(store.userManifestPath()));

    QTemporaryFile third;
    QVERIFY(third.open());
    third.write("third model");
    third.flush();
    error.clear();
    QVERIFY2(store.installUserModel(third.fileName(), QStringLiteral("test_user_rec_other"),
                                    QStringLiteral("rec"), QStringLiteral("en"), QString(), 0, QString(), &error),
             qPrintable(error));

    QFile manifest(store.userManifestPath());
    QVERIFY(manifest.open(QIODevice::ReadOnly));
    const QJsonDocument document = QJsonDocument::fromJson(manifest.readAll());
    QVERIFY(document.isObject());
    const QJsonArray models = document.object().value(QStringLiteral("models")).toArray();
    bool kept = false;
    for (const auto &value : models) {
        if (value.toObject().value(QStringLiteral("id")).toString() == id)
            kept = true;
    }
    QVERIFY2(kept, "the failed install dropped the replaced entry from the next manifest");

    // Clean up the isolated test folder.
    QFile::remove(firstPath);
    if (const ModelInfo *thirdInstalled = store.find(QStringLiteral("test_user_rec_other")))
        QFile::remove(thirdInstalled->absolutePath);
}

int main(int argc, char *argv[])
{
    QStandardPaths::setTestModeEnabled(true);
    QCoreApplication application(argc, argv);
    application.setApplicationName(QStringLiteral("YACReader" YACREADER_APP_NAME_SUFFIX));
    application.setOrganizationName(QStringLiteral("YACReader"));
    OcrModelsTest test;
    return QTest::qExec(&test, argc, argv);
}

#include "main.moc"

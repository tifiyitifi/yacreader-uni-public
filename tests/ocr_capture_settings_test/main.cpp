// Shared OCR capture settings: the reader's file, the library default and
// changed-only writes.
#include "ocr/ocr_capture_settings.h"
#include "yacreader_global.h"

#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QScopeGuard>
#include <QSettings>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QtTest>

using namespace YACReader::OcrCapture;

class OcrCaptureSettingsTest : public QObject
{
    Q_OBJECT

private slots:
    void theReaderSettingsPathIsTheReadersIniFromEveryApplication();
    void theDefaultCaptureFolderFollowsTheLibraryOwnership();
    void aChosenFolderOverridesTheLibraryDefault();
    void theCaptureSettingsRoundTripAndKeepTheirDefaults();
    void theLibraryWritesTheFileTheReaderReads();
    void savingOnlyTheChangedSettingLeavesAnExternalWriteAlone();
    void theNoteSwitchDefaultsOnAndRoundTrips();

private:
    void removeCaptureKeys();
};

void OcrCaptureSettingsTest::removeCaptureKeys()
{
    QSettings settings(readerSettingsFilePath(), QSettings::IniFormat);
    settings.remove(QStringLiteral("ocr/outputDirectory"));
    settings.remove(QStringLiteral("ocr/fileNameTemplate"));
    settings.remove(QStringLiteral("ocr/conflictPolicy"));
    settings.remove(QStringLiteral("ocr/autoConversion"));
    settings.remove(QStringLiteral("ocr/textFontSize"));
    settings.remove(QStringLiteral("ocr/exitAfterSave"));
    settings.remove(QStringLiteral("ocr/balanceFileName"));
    settings.remove(QStringLiteral("ocr/pathLengthLimit"));
    settings.remove(QStringLiteral("OCR_NOTE_ON_ROTATE"));
    settings.sync();
}

void OcrCaptureSettingsTest::theReaderSettingsPathIsTheReadersIniFromEveryApplication()
{
    const QString original = QCoreApplication::applicationName();
    const auto restore = qScopeGuard([&original] { QCoreApplication::setApplicationName(original); });

    QCoreApplication::setApplicationName(QStringLiteral("YACReaderLibrary" YACREADER_APP_NAME_SUFFIX));
    const QFileInfo fromLibrary(readerSettingsFilePath());
    QCOMPARE(fromLibrary.fileName(), QStringLiteral("YACReader.ini"));
    QCOMPARE(QFileInfo(fromLibrary.absolutePath()).fileName(), QStringLiteral("YACReader" YACREADER_APP_NAME_SUFFIX));
    QVERIFY(!fromLibrary.absoluteFilePath().contains(QStringLiteral("YACReaderLibrary")));

    QCoreApplication::setApplicationName(QStringLiteral("YACReader" YACREADER_APP_NAME_SUFFIX));
    QCOMPARE(QDir::cleanPath(readerSettingsFilePath()),
             QDir::cleanPath(YACReader::getSettingsPath() + QStringLiteral("/YACReader.ini")));
}

void OcrCaptureSettingsTest::theDefaultCaptureFolderFollowsTheLibraryOwnership()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());

    const QString root = dir.filePath(QStringLiteral("books"));
    QVERIFY(QDir().mkpath(root));

    // A root that only has the official library folder gets its own hidden
    // capture folder at the root, not a new Uni folder.
    QVERIFY(QDir().mkpath(QDir(root).filePath(YACReader::LibraryPaths::foreignLibraryDataDirectoryName())));
    QCOMPARE(QDir::cleanPath(defaultOutputDirectory(root)),
             QDir::cleanPath(QDir(root).filePath(QStringLiteral(".yacreader-ocr"))));

    QVERIFY(QDir().mkpath(QDir(root).filePath(YACReader::LibraryPaths::libraryDataDirectoryName())));
    QCOMPARE(QDir::cleanPath(defaultOutputDirectory(root)),
             QDir::cleanPath(QDir(root).filePath(QStringLiteral(".yacreaderunilibrary/img"))));

    const QTemporaryDir ownOnly;
    QVERIFY(ownOnly.isValid());
    QVERIFY(QDir().mkpath(QDir(ownOnly.path()).filePath(YACReader::LibraryPaths::libraryDataDirectoryName())));
    QCOMPARE(QDir::cleanPath(defaultOutputDirectory(ownOnly.path())),
             QDir::cleanPath(QDir(ownOnly.path()).filePath(QStringLiteral(".yacreaderunilibrary/img"))));

    // A capture of a plain file has no library root and keeps the Pictures fallback.
    const QString pictures = QDir(QStandardPaths::writableLocation(QStandardPaths::PicturesLocation))
                                     .filePath(QStringLiteral("YACReader OCR"));
    QCOMPARE(QDir::cleanPath(defaultOutputDirectory(QString())), QDir::cleanPath(pictures));
}

void OcrCaptureSettingsTest::aChosenFolderOverridesTheLibraryDefault()
{
    const QString chosen = QStringLiteral("C:/tmp/ocr");
    const QString root = QStringLiteral("C:/work/library");
    QCOMPARE(resolveOutputDirectory(QStringLiteral("  ") + chosen + QStringLiteral("  "), root), chosen);
    QCOMPARE(QDir::cleanPath(resolveOutputDirectory(QString(), root)),
             QDir::cleanPath(defaultOutputDirectory(root)));
}

void OcrCaptureSettingsTest::theCaptureSettingsRoundTripAndKeepTheirDefaults()
{
    removeCaptureKeys();

    const Settings defaults = loadCaptureSettings();
    QVERIFY(defaults.outputDirectory.isEmpty());
    QCOMPARE(defaults.fileNameTemplate, QStringLiteral("{comic}_p{page}_{text}.png"));
    QCOMPARE(defaults.conflictPolicy, QStringLiteral("rename"));
    QCOMPARE(defaults.autoConversion, QStringLiteral("simplified"));
    QCOMPARE(defaults.textFontSize, 0);
    QVERIFY(!defaults.exitAfterSave);
    QVERIFY(defaults.balanceFileName);
    QCOMPARE(defaults.pathLengthLimit, 240);

    Settings saved;
    saved.outputDirectory = QStringLiteral("C:/tmp/ocr");
    saved.fileNameTemplate = QStringLiteral("{series}/{comic}_p{page}.png");
    saved.conflictPolicy = QStringLiteral("overwrite");
    saved.autoConversion = QStringLiteral("off");
    saved.textFontSize = 13;
    saved.exitAfterSave = true;
    saved.balanceFileName = false;
    saved.pathLengthLimit = 180;
    saveCaptureSettings(saved);

    const Settings loaded = loadCaptureSettings();
    QCOMPARE(loaded.outputDirectory, saved.outputDirectory);
    QCOMPARE(loaded.fileNameTemplate, saved.fileNameTemplate);
    QCOMPARE(loaded.conflictPolicy, saved.conflictPolicy);
    QCOMPARE(loaded.autoConversion, saved.autoConversion);
    QCOMPARE(loaded.textFontSize, saved.textFontSize);
    QCOMPARE(loaded.exitAfterSave, saved.exitAfterSave);
    QCOMPARE(loaded.balanceFileName, saved.balanceFileName);
    QCOMPARE(loaded.pathLengthLimit, saved.pathLengthLimit);

    // Stored values outside the allowed ranges or not known fall back per field.
    QSettings raw(readerSettingsFilePath(), QSettings::IniFormat);
    raw.setValue(QStringLiteral("ocr/conflictPolicy"), QStringLiteral("unknown"));
    raw.setValue(QStringLiteral("ocr/autoConversion"), QStringLiteral("unknown"));
    raw.setValue(QStringLiteral("ocr/pathLengthLimit"), 5000);
    raw.setValue(QStringLiteral("ocr/textFontSize"), 200);
    raw.sync();
    const Settings repaired = loadCaptureSettings();
    QCOMPARE(repaired.conflictPolicy, QStringLiteral("rename"));
    QCOMPARE(repaired.autoConversion, QStringLiteral("simplified"));
    QCOMPARE(repaired.pathLengthLimit, MaxPathLength);
    QCOMPARE(repaired.textFontSize, MaxTextFontSize);

    removeCaptureKeys();
}

void OcrCaptureSettingsTest::theLibraryWritesTheFileTheReaderReads()
{
    removeCaptureKeys();
    const QString original = QCoreApplication::applicationName();
    const auto restore = qScopeGuard([this, &original] {
        QCoreApplication::setApplicationName(original);
        removeCaptureKeys();
    });

    QCoreApplication::setApplicationName(QStringLiteral("YACReaderLibrary" YACREADER_APP_NAME_SUFFIX));
    Settings libraryView;
    libraryView.outputDirectory = QStringLiteral("C:/tmp/from-library");
    libraryView.fileNameTemplate = QStringLiteral("{comic}_p{p}.png");
    libraryView.pathLengthLimit = 200;
    saveCaptureSettings(libraryView);
    saveNoteOnTurnedPage(false);

    QCoreApplication::setApplicationName(QStringLiteral("YACReader" YACREADER_APP_NAME_SUFFIX));
    const Settings readerView = loadCaptureSettings();
    QCOMPARE(readerView.outputDirectory, libraryView.outputDirectory);
    QCOMPARE(readerView.fileNameTemplate, libraryView.fileNameTemplate);
    QCOMPARE(readerView.pathLengthLimit, libraryView.pathLengthLimit);
    QVERIFY(!noteOnTurnedPage());
}

void OcrCaptureSettingsTest::savingOnlyTheChangedSettingLeavesAnExternalWriteAlone()
{
    removeCaptureKeys();

    Settings baseline;
    baseline.outputDirectory = QStringLiteral("C:/tmp/old");
    baseline.fileNameTemplate = QStringLiteral("{comic}_p{page}.png");
    baseline.pathLengthLimit = 240;
    saveCaptureSettings(baseline);

    const Settings loaded = loadCaptureSettings();

    // Another process (the reader's Shift+S panel) writes while the library's
    // Options dialog is open. Its changes must not be rewritten by the library
    // Save when the library did not edit those fields.
    QSettings external(readerSettingsFilePath(), QSettings::IniFormat);
    external.setValue(QStringLiteral("ocr/outputDirectory"), QStringLiteral("C:/tmp/external"));
    external.setValue(QStringLiteral("ocr/exitAfterSave"), true);
    external.sync();

    Settings changed = loaded;
    changed.fileNameTemplate = QStringLiteral("{title}_p{page}.png");
    saveCaptureSettings(changed, loaded);

    QSettings stored(readerSettingsFilePath(), QSettings::IniFormat);
    QCOMPARE(stored.value(QStringLiteral("ocr/outputDirectory")).toString(), QStringLiteral("C:/tmp/external"));
    QCOMPARE(stored.value(QStringLiteral("ocr/fileNameTemplate")).toString(), QStringLiteral("{title}_p{page}.png"));
    QVERIFY(stored.value(QStringLiteral("ocr/exitAfterSave"), false).toBool());

    removeCaptureKeys();
}

void OcrCaptureSettingsTest::theNoteSwitchDefaultsOnAndRoundTrips()
{
    removeCaptureKeys();
    QVERIFY(noteOnTurnedPage());

    saveNoteOnTurnedPage(false);
    QVERIFY(!noteOnTurnedPage());
    saveNoteOnTurnedPage(true);
    QVERIFY(noteOnTurnedPage());

    removeCaptureKeys();
}

int main(int argc, char *argv[])
{
    QStandardPaths::setTestModeEnabled(true);
    QCoreApplication application(argc, argv);
    application.setApplicationName(QStringLiteral("YACReader" YACREADER_APP_NAME_SUFFIX));
    application.setOrganizationName(QStringLiteral("YACReader"));

    OcrCaptureSettingsTest test;
    return QTest::qExec(&test, argc, argv);
}

#include "main.moc"

#include "appearance_configuration.h"

#include <QSettings>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>

// The reader and the library are handed the same appearance file: the theme a user chooses in
// one is the theme of the other, and the choice an older build left in the application's own
// ini moves to that file once.
class AppearanceConfigurationTest : public QObject
{
    Q_OBJECT

private slots:
    void writesTheSelectionToTheSharedFile();
    void movesTheSelectionAnApplicationAlreadyHad();
    void keepsTheSharedSelectionOverTheOldOne();
    void aMissingSelectionUsesTheDefaults();
    void cutColorsAreStoredWithTheAppearanceAndSurviveAThemeChange();
};

namespace {
void writeSelection(const QString &path, const QString &mode, const QString &darkId = { })
{
    QSettings settings(path, QSettings::IniFormat);
    settings.beginGroup("Appearance");
    settings.setValue("ThemeMode", mode);
    if (!darkId.isEmpty())
        settings.setValue("DarkThemeId", darkId);
    settings.endGroup();
}

QString storedMode(const QString &path)
{
    QSettings settings(path, QSettings::IniFormat);
    return settings.value("Appearance/ThemeMode").toString();
}
}

void AppearanceConfigurationTest::writesTheSelectionToTheSharedFile()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const auto shared = dir.filePath("YACReaderCommon.ini");

    AppearanceConfiguration first(shared);
    QCOMPARE(first.selection().mode, ThemeMode::FollowSystem);
    QCOMPARE(first.selection().lightThemeId, QString("builtin/light"));
    QCOMPARE(first.selection().darkThemeId, QString("builtin/dark"));

    first.setMode(ThemeMode::Dark);
    first.setDarkThemeId("user/night");
    QCOMPARE(storedMode(shared), QString("Dark"));

    // the second application reads what the first one wrote, and cannot tell the difference
    AppearanceConfiguration second(shared);
    QCOMPARE(second.selection().mode, ThemeMode::Dark);
    QCOMPARE(second.selection().darkThemeId, QString("user/night"));
}

void AppearanceConfigurationTest::movesTheSelectionAnApplicationAlreadyHad()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const auto shared = dir.filePath("YACReaderCommon.ini");
    const auto legacy = dir.filePath("YACReaderLibrary.ini");

    // nothing shared yet, but the application had already chosen a theme for itself
    writeSelection(legacy, "Dark", "user/night");

    AppearanceConfiguration config(shared, legacy);
    QCOMPARE(config.selection().mode, ThemeMode::Dark);
    QCOMPARE(config.selection().darkThemeId, QString("user/night"));

    // the choice moved: the shared file holds it, and the old file is not read again
    QCOMPARE(storedMode(shared), QString("Dark"));
    writeSelection(legacy, "Light");

    AppearanceConfiguration again(shared, legacy);
    QCOMPARE(again.selection().mode, ThemeMode::Dark);
    QCOMPARE(again.selection().darkThemeId, QString("user/night"));
}

void AppearanceConfigurationTest::keepsTheSharedSelectionOverTheOldOne()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const auto shared = dir.filePath("YACReaderCommon.ini");
    const auto legacy = dir.filePath("YACReader.ini");

    // the setting is already shared: an ini both applications still carry means nothing
    writeSelection(shared, "Light");
    writeSelection(legacy, "Dark", "user/night");

    AppearanceConfiguration config(shared, legacy);
    QCOMPARE(config.selection().mode, ThemeMode::Light);
    QCOMPARE(config.selection().darkThemeId, QString("builtin/dark"));
    QCOMPARE(storedMode(shared), QString("Light"));
}

void AppearanceConfigurationTest::aMissingSelectionUsesTheDefaults()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());

    AppearanceConfiguration config(dir.filePath("nothing-here.ini"), dir.filePath("nor-here.ini"));
    QCOMPARE(config.selection().mode, ThemeMode::FollowSystem);
    QCOMPARE(config.selection().fixedThemeId, QString("builtin/classic"));
}

void AppearanceConfigurationTest::cutColorsAreStoredWithTheAppearanceAndSurviveAThemeChange()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const auto shared = dir.filePath("YACReaderCommon.ini");

    AppearanceConfiguration config(shared);
    QCOMPARE(config.cutInOutColor().name(), AppearanceConfiguration::defaultCutInOutColor().name());
    QCOMPARE(config.cutRemovalColor().name(), AppearanceConfiguration::defaultCutRemovalColor().name());

    QSignalSpy spy(&config, &AppearanceConfiguration::cutColorsChanged);
    config.setCutInOutColor(QColor(0, 255, 0));
    config.setCutRemovalColor(QColor(QStringLiteral("#ff00ff")));
    QCOMPARE(spy.count(), 2);
    QCOMPARE(config.cutInOutColor().name(), QString("#00ff00"));
    QCOMPARE(config.cutRemovalColor().name(), QString("#ff00ff"));

    // The two keys live in the same group as the theme choice but are not part
    // of it: the theme is untouched, and the colours come back on their own.
    QCOMPARE(config.selection().mode, ThemeMode::FollowSystem);
    AppearanceConfiguration again(shared);
    QCOMPARE(again.cutInOutColor().name(), QString("#00ff00"));
    QCOMPARE(again.cutRemovalColor().name(), QString("#ff00ff"));

    // An invalid colour is not stored, and a stored value that no longer parses
    // falls back to the built-in one instead of a brush that paints nothing.
    const int changes = spy.count();
    again.setCutInOutColor(QColor());
    QCOMPARE(spy.count(), changes);
    QCOMPARE(again.cutInOutColor().name(), QString("#00ff00"));

    QSettings broken(shared, QSettings::IniFormat);
    broken.setValue("Appearance/CutRemovalColor", "not-a-colour");
    broken.sync();
    AppearanceConfiguration fallback(shared);
    QCOMPARE(fallback.cutRemovalColor().name(), AppearanceConfiguration::defaultCutRemovalColor().name());
}

QTEST_GUILESS_MAIN(AppearanceConfigurationTest)

#include "main.moc"

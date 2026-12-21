#include "appearance_configuration.h"

#include <QSettings>

static constexpr auto kGroup = "Appearance";
static constexpr auto kMode = "ThemeMode";
static constexpr auto kLightId = "LightThemeId";
static constexpr auto kDarkId = "DarkThemeId";
static constexpr auto kFixedId = "FixedThemeId";
// Cut marks: reader-only, shared like the rest of the group, never written by a theme.
static constexpr auto kCutInOutColor = "CutInOutColor";
static constexpr auto kCutRemovalColor = "CutRemovalColor";

// A stored colour that no longer parses falls back to the default instead of
// leaving an invalid brush behind.
static QColor colorFromSetting(const QString &value, const QColor &fallback)
{
    const QColor color = QColor::fromString(value);
    return color.isValid() ? color : fallback;
}

static QString themeModeToString(ThemeMode mode)
{
    switch (mode) {
    case ThemeMode::FollowSystem:
        return "FollowSystem";
    case ThemeMode::Light:
        return "Light";
    case ThemeMode::Dark:
        return "Dark";
    case ThemeMode::ForcedTheme:
        return "ForcedTheme";
    }
    return "FollowSystem";
}

static ThemeMode themeModeFromString(const QString &s)
{
    if (s == "Light")
        return ThemeMode::Light;
    if (s == "Dark")
        return ThemeMode::Dark;
    if (s == "ForcedTheme")
        return ThemeMode::ForcedTheme;
    return ThemeMode::FollowSystem;
}

AppearanceConfiguration::AppearanceConfiguration(const QString &settingsFilePath,
                                                 const QString &legacySettingsFilePath,
                                                 QObject *parent)
    : QObject(parent), path(settingsFilePath), legacyPath(legacySettingsFilePath)
{
    load();
}

void AppearanceConfiguration::load()
{
    QSettings s(path, QSettings::IniFormat);
    s.beginGroup(kGroup);
    const bool stored = s.contains(kMode);
    s.endGroup();

    // The reader and the library share one appearance: the first one to run after the setting
    // moved brings the choice its own ini already had, and neither ini is read again.
    if (!stored)
        migrateLegacySelection();

    QSettings current(path, QSettings::IniFormat);
    current.beginGroup(kGroup);
    sel.mode = themeModeFromString(current.value(kMode, "FollowSystem").toString());
    sel.lightThemeId = current.value(kLightId, sel.lightThemeId).toString();
    sel.darkThemeId = current.value(kDarkId, sel.darkThemeId).toString();
    sel.fixedThemeId = current.value(kFixedId, sel.fixedThemeId).toString();
    cutInOut = colorFromSetting(current.value(kCutInOutColor, cutInOut.name(QColor::HexRgb)).toString(), cutInOut);
    cutRemoval = colorFromSetting(current.value(kCutRemovalColor, cutRemoval.name(QColor::HexRgb)).toString(), cutRemoval);
    current.endGroup();
}

void AppearanceConfiguration::migrateLegacySelection()
{
    if (legacyPath.isEmpty() || legacyPath == path)
        return;

    QSettings legacy(legacyPath, QSettings::IniFormat);
    legacy.beginGroup(kGroup);
    if (!legacy.contains(kMode)) {
        legacy.endGroup();
        return;
    }

    QSettings target(path, QSettings::IniFormat);
    target.beginGroup(kGroup);
    for (const auto key : { kMode, kLightId, kDarkId, kFixedId }) {
        if (legacy.contains(key))
            target.setValue(key, legacy.value(key));
    }
    target.endGroup();
    legacy.endGroup();
}

void AppearanceConfiguration::write(const QString &key, const QString &value)
{
    QSettings s(path, QSettings::IniFormat);
    s.beginGroup(kGroup);
    s.setValue(key, value);
    s.endGroup();
}

void AppearanceConfiguration::setMode(ThemeMode mode)
{
    if (sel.mode == mode)
        return;
    sel.mode = mode;
    write(kMode, themeModeToString(mode));
    emit selectionChanged();
}

void AppearanceConfiguration::setLightThemeId(const QString &id)
{
    if (sel.lightThemeId == id)
        return;
    sel.lightThemeId = id;
    write(kLightId, id);
    emit selectionChanged();
}

void AppearanceConfiguration::setDarkThemeId(const QString &id)
{
    if (sel.darkThemeId == id)
        return;
    sel.darkThemeId = id;
    write(kDarkId, id);
    emit selectionChanged();
}

void AppearanceConfiguration::setFixedThemeId(const QString &id)
{
    if (sel.fixedThemeId == id)
        return;
    sel.fixedThemeId = id;
    write(kFixedId, id);
    emit selectionChanged();
}

void AppearanceConfiguration::setCutInOutColor(const QColor &color)
{
    if (!color.isValid())
        return;
    const QColor normalized(color.red(), color.green(), color.blue());
    if (normalized == cutInOut)
        return;
    cutInOut = normalized;
    write(kCutInOutColor, normalized.name(QColor::HexRgb));
    emit cutColorsChanged();
}

void AppearanceConfiguration::setCutRemovalColor(const QColor &color)
{
    if (!color.isValid())
        return;
    const QColor normalized(color.red(), color.green(), color.blue());
    if (normalized == cutRemoval)
        return;
    cutRemoval = normalized;
    write(kCutRemovalColor, normalized.name(QColor::HexRgb));
    emit cutColorsChanged();
}

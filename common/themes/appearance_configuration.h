#ifndef APPEARANCE_CONFIGURATION_H
#define APPEARANCE_CONFIGURATION_H

#include <QColor>
#include <QObject>
#include <QString>

enum class ThemeMode {
    FollowSystem,
    Light,
    Dark,
    ForcedTheme,
};

struct ThemeSelection {
    ThemeMode mode = ThemeMode::FollowSystem;
    QString lightThemeId = "builtin/light";
    QString darkThemeId = "builtin/dark";
    QString fixedThemeId = "builtin/classic";
};

// Persists theme selection settings to a QSettings INI file under the
// [Appearance] group. All access is on-demand (no persistent QSettings handle)
// so the caller does not need to manage a QSettings lifetime.
//
// The reader and the library share this selection: they are handed the common settings file,
// so the theme of one is the theme of the other. The user theme directories stay per app (the
// two Theme JSON schemas differ), only the choice is shared.
//
// The same group holds the two colours of the reader's cut marks. They are not part of a
// theme: switching themes must not reset colours the reader picked. Only the reader reads
// them; the library's widget does not offer them.
class AppearanceConfiguration : public QObject
{
    Q_OBJECT
public:
    // The colours a new settings file starts with: the ones the page editor always used.
    static QColor defaultCutInOutColor() { return QColor(0x5B, 0x9B, 0xD5); }
    static QColor defaultCutRemovalColor() { return QColor(0xC6, 0x28, 0x28); }

    // `legacySettingsFilePath` is where the selection was stored before it was shared, the
    // ini of the application. It is read once, when the common file has no selection yet, so
    // a user who had already chosen a theme does not have to choose it again.
    explicit AppearanceConfiguration(const QString &settingsFilePath,
                                     const QString &legacySettingsFilePath = { },
                                     QObject *parent = nullptr);

    ThemeSelection selection() const { return sel; }

    void setMode(ThemeMode mode);
    void setLightThemeId(const QString &id);
    void setDarkThemeId(const QString &id);
    void setFixedThemeId(const QString &id);

    // The colour of the in/out marks (the ranges to keep, in the segment list and the page
    // rail) and of the removal marks (the runs and the minus on the page).
    QColor cutInOutColor() const { return cutInOut; }
    QColor cutRemovalColor() const { return cutRemoval; }
    void setCutInOutColor(const QColor &color);
    void setCutRemovalColor(const QColor &color);

signals:
    void selectionChanged();
    // The two cut colours changed, live: the panels repaint without a theme reload.
    void cutColorsChanged();

private:
    QString path;
    QString legacyPath;
    ThemeSelection sel;
    QColor cutInOut = defaultCutInOutColor();
    QColor cutRemoval = defaultCutRemovalColor();

    void load();
    // Moves the four keys of a file that stored them before they were shared.
    void migrateLegacySelection();
    void write(const QString &key, const QString &value);
};

#endif // APPEARANCE_CONFIGURATION_H

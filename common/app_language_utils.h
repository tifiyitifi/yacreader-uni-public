#ifndef APP_LANGUAGE_UTILS_H
#define APP_LANGUAGE_UTILS_H

#include "yacreader_global_gui.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QLocale>
#include <QRegularExpression>
#include <QSet>
#include <QTranslator>

#include <algorithm>
#include <utility>

namespace YACReader::UiLanguage {

struct LanguageOption {
    QString code;
    QString displayName;
};

inline QStringList translationDirectories()
{
    QStringList directories;
#if defined(Q_OS_UNIX) && !defined(Q_OS_MACOS)
    directories << QString(DATADIR) + "/yacreader/languages";
#endif
    directories << QCoreApplication::applicationDirPath() + "/languages";
    directories.removeDuplicates();
    return directories;
}

inline bool loadFromLocale(QTranslator &translator, const QString &prefix, const QLocale &locale)
{
    const auto dirs = translationDirectories();
    for (const auto &dir : dirs) {
        if (translator.load(locale, prefix, "_", dir))
            return true;
    }

    return false;
}

// The language picker stores the suffix of an installed file (e.g. pt_PT), so that file is tried first.
// QTranslator::load(QLocale, ...) walks pt_Latn_PT -> pt before trying pt_PT, so a generic pt file would shadow pt_PT
inline bool loadFromLanguageCode(QTranslator &translator, const QString &prefix, const QString &languageCode)
{
    const auto dirs = translationDirectories();
    for (const auto &dir : dirs) {
        if (translator.load(prefix + "_" + languageCode, dir))
            return true;
    }

    return false;
}

inline bool loadTranslator(QTranslator &translator, const QString &prefix, const QString &languageOverride = QString())
{
    auto selectedLanguage = languageOverride.trimmed();
    if (!selectedLanguage.isEmpty()) {
        selectedLanguage.replace('-', '_');

        if (loadFromLanguageCode(translator, prefix, selectedLanguage))
            return true;

        if (loadFromLocale(translator, prefix, QLocale(selectedLanguage)))
            return true;

        auto baseLanguage = selectedLanguage.section('_', 0, 0);
        if (baseLanguage != selectedLanguage && loadFromLocale(translator, prefix, QLocale(baseLanguage)))
            return true;
    }

    return loadFromLocale(translator, prefix, QLocale());
}

inline QTranslator &appTranslator()
{
    static QTranslator translator;
    return translator;
}

// The language the UI actually ends up in: the override that was applied, or the system
// locale when there is none. Recorded by applyLanguage(), so the about/help pages use the
// same language as the .qm files.
inline QString &activeLanguageCodeStorage()
{
    static QString code;
    return code;
}

inline QString activeLanguageCode()
{
    const QString &recorded = activeLanguageCodeStorage();
    return recorded.isEmpty() ? QLocale().name() : recorded;
}

inline bool applyLanguage(const QString &prefix, const QString &languageOverride = QString())
{
    auto &translator = appTranslator();
    QCoreApplication::removeTranslator(&translator);
    const auto loaded = loadTranslator(translator, prefix, languageOverride);
    QCoreApplication::installTranslator(&translator);

    const auto requested = languageOverride.trimmed();
    activeLanguageCodeStorage() = (loaded && !requested.isEmpty()) ? QString(requested).replace('-', '_')
                                                                   : QLocale().name();
    return loaded;
}

// ":/files/about.html" -> ":/files/about_zh_CN.html" when the UI language has a translated
// page. Only Simplified and Traditional Chinese are translated; a Hong Kong or Macau UI reads
// the traditional one. Falls back to `path`.
inline QString localizedHelpFile(const QString &path)
{
    const QFileInfo file(path);
    const QString base = file.completeBaseName();
    const QString suffix = file.suffix();
    const QString directory = file.path();
    const QString code = activeLanguageCode();

    QStringList candidates;
    if (!code.isEmpty()) {
        candidates << code;

        const QString language = code.section('_', 0, 0);
        if (language == QStringLiteral("zh") && code != QStringLiteral("zh_CN"))
            candidates << QStringLiteral("zh_TW");
        if (language != code)
            candidates << language;
    }

    for (const auto &candidate : std::as_const(candidates)) {
        const QString candidatePath = directory + "/" + base + "_" + candidate + "." + suffix;
        if (QFile::exists(candidatePath))
            return candidatePath;
    }

    return path;
}

inline QString languageDisplayName(const QString &languageCode)
{
    QLocale locale(languageCode);

    QString languageName = locale.nativeLanguageName();
    if (languageName.isEmpty())
        languageName = QLocale::languageToString(locale.language());

    if (languageName.isEmpty())
        languageName = languageCode;

    QString territoryName;
    if (locale.territory() != QLocale::AnyTerritory)
        territoryName = locale.nativeTerritoryName();

    if (!territoryName.isEmpty())
        return QString("%1 (%2)").arg(languageName, territoryName);

    return languageName;
}

inline QList<LanguageOption> availableLanguages(const QString &prefix)
{
    QSet<QString> languageCodes;
    const auto pattern = QRegularExpression(
            "^" + QRegularExpression::escape(prefix) + "_(.+)\\.qm$");

    const auto dirs = translationDirectories();
    for (const auto &dirPath : dirs) {
        QDir dir(dirPath);
        if (!dir.exists())
            continue;

        const auto files = dir.entryList(
                QStringList { prefix + "_*.qm" }, QDir::Files, QDir::Name);
        for (const auto &file : files) {
            auto match = pattern.match(file);
            if (match.hasMatch())
                languageCodes.insert(match.captured(1));
        }
    }

    QList<LanguageOption> options;
    for (const auto &languageCode : languageCodes) {
        options.append({ languageCode, languageDisplayName(languageCode) });
    }

    std::sort(options.begin(), options.end(), [](const LanguageOption &lhs, const LanguageOption &rhs) {
        return lhs.displayName.localeAwareCompare(rhs.displayName) < 0;
    });

    return options;
}

} // namespace YACReader::UiLanguage

#endif // APP_LANGUAGE_UTILS_H

#include "configuration.h"

#include <QCoreApplication>
#include <QFile>
#include <QMessageBox>
#include <QStringList>
#include <QTextStream>

Configuration::Configuration()
{
}

QSettings *Configuration::getSettings()
{
    return settings;
}

void Configuration::load(QSettings *settings)
{
    this->settings = settings;

    // TODO set defaults
    if (!settings->contains(PATH))
        settings->setValue(PATH, ".");
    if (!settings->contains(GO_TO_FLOW_SIZE))
        settings->setValue(GO_TO_FLOW_SIZE, QSize(126, 200));
    if (!settings->contains(MAG_GLASS_SIZE))
        settings->setValue(MAG_GLASS_SIZE, QSize(350, 175));
    if (!settings->contains(MAG_GLASS_ZOOM))
        settings->setValue(MAG_GLASS_ZOOM, 0.5);
    if (!settings->contains(MAG_GLASS_CIRCULAR))
        settings->setValue(MAG_GLASS_CIRCULAR, false);
    if (!settings->contains(MAG_GLASS_RING))
        settings->setValue(MAG_GLASS_RING, true);
    if (!settings->contains(MAG_GLASS_EDGE_EASE))
        settings->setValue(MAG_GLASS_EDGE_EASE, true);
    if (!settings->contains(FLOW_TYPE))
        settings->setValue(FLOW_TYPE, 0);
    if (!settings->contains(FULLSCREEN))
        settings->setValue(FULLSCREEN, false);
    if (!settings->contains(DOUBLE_PAGE))
        settings->setValue(DOUBLE_PAGE, false);
    if (!settings->contains(SHOW_TOOLBARS))
        settings->setValue(SHOW_TOOLBARS, true);
    if (!settings->contains(QUICK_NAVI_MODE))
        settings->setValue(QUICK_NAVI_MODE, false);

    // webtoon: the cutting values of an older reader were its user's to tune,
    // because the rule needed tuning. The rule reads the drawing now, so an old
    // settings file is replaced once with the set that works for most books; after
    // that the values are the reader's again (they are still writable, for a
    // developer who has to look at one book). Version 2 retires the page self-check:
    // its key is removed, because a continuous drawing is no longer cut to fit a
    // line the reader chose. Version 3 sets the margin to the five pixels of the
    // blank-map rule: every blank keeps a hairline on each side, inside a page and
    // at a page turn alike.
    constexpr int kWebtoonSettingsVersion = 3;
    if (settings->value(WEBTOON_SETTINGS_VERSION, 0).toInt() < kWebtoonSettingsVersion) {
        applyWebtoonDefaults();
        settings->setValue(WEBTOON_SETTINGS_VERSION, kWebtoonSettingsVersion);
    }
}

void Configuration::applyWebtoonDefaults()
{
    if (settings == nullptr) {
        return;
    }
    settings->setValue(WEBTOON_PAGE_ASPECT, 2.0);
    settings->setValue(WEBTOON_MIN_PANEL_ASPECT, 0.45);
    settings->setValue(WEBTOON_BAND_DRIFT, 3);
    settings->setValue(WEBTOON_GAP_MODE, int(Webtoon::GapMode::Compress));
    settings->setValue(WEBTOON_GAP_MARGIN_MODE, int(Webtoon::GapMarginMode::Fixed));
    settings->setValue(WEBTOON_GAP_MARGIN_PIXELS, 5);
    settings->setValue(WEBTOON_WIDTH_TOLERANCE, 1);

    // The keys of rules that no longer exist: the slicer decides these from the
    // measurement, so a value left over from an older reader must not come back.
    settings->remove(WEBTOON_KEEP_LONG_PAGE);
    settings->remove(WEBTOON_TEXT_SOURCE);
    settings->remove(WEBTOON_MAX_PAGE_HEIGHT);
    settings->remove(WEBTOON_KEEP_GAPS);
    settings->remove(WEBTOON_PAGE_HEIGHT_RATIO);
}
void Configuration::updateOpenRecentList(QString path)
{
    QStringList list = openRecentList();
    list.removeAll(path);
    list.prepend(path);
    // TODO: Make list lenght configurable
    while (list.length() > getOpenRecentSize()) {
        list.removeLast();
    }
    settings->setValue("recentFiles", list);
}

void Configuration::setLastComic(const LastComic &comic)
{
    settings->setValue("lastComicPath", comic.path);
    settings->setValue("lastComicLibraryId", comic.libraryId);
    settings->setValue("lastComicId", comic.comicId);
    settings->setValue("lastComicSource", static_cast<int>(comic.source.source));
    settings->setValue("lastComicSourceId", comic.source.sourceId);
    settings->setValue("lastComicEntryId", comic.source.entryId);
    // history: the page the comic was read on, so "open latest comic" shows the same list
    settings->setValue("lastComicHistoryOffset", comic.source.historyOffset);
    settings->setValue("lastComicHistoryEveryLibrary", comic.source.historyEveryLibrary);
}

Configuration::LastComic Configuration::lastComic() const
{
    LastComic comic;
    comic.path = settings->value("lastComicPath").toString();
    comic.libraryId = settings->value("lastComicLibraryId").toULongLong();
    comic.comicId = settings->value("lastComicId").toLongLong();

    // A source this version does not know reads as a plain folder, which is what a comic
    // without a library is.
    const int source = settings->value("lastComicSource", static_cast<int>(OpenComicSource::Folder)).toInt();
    const bool known = source >= static_cast<int>(OpenComicSource::Folder) && source <= static_cast<int>(OpenComicSource::Trash);
    comic.source = OpenComicSource {
        known ? static_cast<OpenComicSource::Source>(source) : OpenComicSource::Folder,
        settings->value("lastComicSourceId").toULongLong(),
        settings->value("lastComicEntryId").toULongLong()
    };
    comic.source.historyOffset = settings->value("lastComicHistoryOffset").toInt();
    comic.source.historyEveryLibrary = settings->value("lastComicHistoryEveryLibrary").toBool();

    return comic;
}

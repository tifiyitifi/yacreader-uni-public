#include "random_comic.h"
#include "random_comic_history.h"
#include "yacreader_global.h"

#include <QFile>
#include <QRandomGenerator>
#include <QSet>
#include <QSettings>
#include <QStandardPaths>
#include <QStringList>
#include <QTest>

using namespace YACReader;

namespace {

constexpr qint64 kNow = 1700000000;
constexpr qint64 kDay = 86400;

struct Candidate {
    int id = 0;
    ComicRandomState state = ComicRandomState::Unread;
    qint64 added = 0;
    QString historyKey;
};

bool allowed(const Candidate &candidate, int exclude)
{
    return candidate.id != exclude;
}

double weightOf(const Candidate &candidate, const RandomComicPreferences &preferences)
{
    return randomComicWeight(candidate.state, preferences);
}

QList<Candidate> makeCandidates()
{
    QList<Candidate> candidates;
    for (int i = 0; i < 100; ++i)
        candidates.append(Candidate { i, ComicRandomState::Unread });
    for (int i = 100; i < 160; ++i)
        candidates.append(Candidate { i, ComicRandomState::Started });
    for (int i = 160; i < 200; ++i)
        candidates.append(Candidate { i, ComicRandomState::Read });
    return candidates;
}

int countOf(const QHash<ComicRandomState, int> &counts, ComicRandomState state)
{
    return counts.value(state, 0);
}

void removeHistoryFiles()
{
    const QString path = randomComicHistoryFilePath();
    QFile::remove(path);
    QFile::remove(path + QStringLiteral(".lock"));
}

}

class RandomComicTest : public QObject
{
    Q_OBJECT

private slots:
    void initTestCase();
    void cleanupTestCase();

    void readingStateUsesTheLastPageAsFinished();
    void weightedPickFavoursUnreadAndKeepsFinishedReachable();
    void uniformModeIgnoresTheWeights();
    void aZeroTotalWeightFallsBackToUniform();
    void recentUpdatesUseTheConfiguredWindow();
    void historyMultiplierDecaysFromTheNewestPick();
    void randomHistoryRemembersPicksAndDropsTheOldest();
    void aZeroHistoryLimitTurnsTheHistoryOff();
    void combinedWeightsMultiplyReadingUpdateAndHistory();
    void preferencesRoundTripThroughTheCommonSettings();
    void savingOnlyTheChangedRandomPreferenceLeavesAnExternalWriteAlone();
    void unusableStoredWeightsFallBackToTheDefaults();
};

void RandomComicTest::initTestCase()
{
    QStandardPaths::setTestModeEnabled(true);
    QVERIFY(YACReader::getCommonSettingsFilePath().contains(QStringLiteral("qttest")));
    QFile::remove(YACReader::getCommonSettingsFilePath());
    removeHistoryFiles();
}

void RandomComicTest::cleanupTestCase()
{
    QFile::remove(YACReader::getCommonSettingsFilePath());
    removeHistoryFiles();
}

void RandomComicTest::readingStateUsesTheLastPageAsFinished()
{
    QCOMPARE(comicRandomState(false, false, 0, 20), ComicRandomState::Unread);
    QCOMPARE(comicRandomState(true, false, 0, 20), ComicRandomState::Read);
    QCOMPARE(comicRandomState(false, true, 5, 20), ComicRandomState::Started);
    QCOMPARE(comicRandomState(false, false, 5, 20), ComicRandomState::Started);
    QCOMPARE(comicRandomState(false, true, 20, 20), ComicRandomState::Read);
    // an unknown page count cannot be "the last page"; only the read flag finishes it
    QCOMPARE(comicRandomState(false, true, 5, 0), ComicRandomState::Started);
    QCOMPARE(comicRandomState(true, false, 0, 0), ComicRandomState::Read);
}

void RandomComicTest::weightedPickFavoursUnreadAndKeepsFinishedReachable()
{
    const QList<Candidate> candidates = makeCandidates();
    const RandomComicPreferences preferences;
    QCOMPARE(preferences.mode, RandomComicMode::Weighted);
    QCOMPARE(preferences.unreadWeight, 1.0);
    QCOMPARE(preferences.startedWeight, 0.25);
    QCOMPARE(preferences.readWeight, 0.02);

    QRandomGenerator generator(20261217);
    QHash<ComicRandomState, int> counts;
    for (int draw = 0; draw < 12000; ++draw) {
        const auto picked = pickWeightedRandom(
                candidates, [](const Candidate &candidate) { return allowed(candidate, -1); },
                [&preferences](const Candidate &candidate) { return weightOf(candidate, preferences); },
                preferences, generator);
        QVERIFY(picked.has_value());
        ++counts[picked->state];
    }

    const int unread = countOf(counts, ComicRandomState::Unread);
    const int started = countOf(counts, ComicRandomState::Started);
    const int read = countOf(counts, ComicRandomState::Read);
    QVERIFY2(unread > started + read, qPrintable(QStringLiteral("unread %1 started %2 read %3").arg(unread).arg(started).arg(read)));
    QVERIFY2(started > read, qPrintable(QStringLiteral("started %1 read %2").arg(started).arg(read)));
    // finished comics still appear, just rarely (about 2% of draws)
    QVERIFY2(read > 0, qPrintable(QStringLiteral("read %1").arg(read)));
}

void RandomComicTest::uniformModeIgnoresTheWeights()
{
    const QList<Candidate> candidates = makeCandidates();
    RandomComicPreferences preferences;
    preferences.mode = RandomComicMode::Uniform;
    // the weights are deliberately lopsided; uniform must ignore them
    preferences.unreadWeight = 0.0;
    preferences.startedWeight = 0.0;
    preferences.readWeight = 100.0;

    QRandomGenerator generator(20261217);
    QHash<ComicRandomState, int> counts;
    for (int draw = 0; draw < 12000; ++draw) {
        const auto picked = pickWeightedRandom(
                candidates, [](const Candidate &candidate) { return allowed(candidate, -1); },
                [&preferences](const Candidate &candidate) { return weightOf(candidate, preferences); },
                preferences, generator);
        QVERIFY(picked.has_value());
        ++counts[picked->state];
    }

    // the groups hold 100, 60 and 40 of the 200 candidates: 6000, 3600 and 2400 of 12000 draws
    QVERIFY(qAbs(countOf(counts, ComicRandomState::Unread) - 6000) < 300);
    QVERIFY(qAbs(countOf(counts, ComicRandomState::Started) - 3600) < 300);
    QVERIFY(qAbs(countOf(counts, ComicRandomState::Read) - 2400) < 300);
}

void RandomComicTest::aZeroTotalWeightFallsBackToUniform()
{
    const QList<Candidate> candidates { Candidate { 1, ComicRandomState::Unread },
                                        Candidate { 2, ComicRandomState::Started },
                                        Candidate { 3, ComicRandomState::Read } };
    RandomComicPreferences preferences;
    preferences.unreadWeight = 0.0;
    preferences.startedWeight = 0.0;
    preferences.readWeight = 0.0;

    QRandomGenerator generator(7);
    QSet<int> seen;
    for (int draw = 0; draw < 300; ++draw) {
        const auto picked = pickWeightedRandom(
                candidates, [](const Candidate &candidate) { return allowed(candidate, -1); },
                [&preferences](const Candidate &candidate) { return weightOf(candidate, preferences); },
                preferences, generator);
        QVERIFY(picked.has_value());
        seen.insert(picked->id);
    }
    QCOMPARE(seen.size(), 3);
}

void RandomComicTest::recentUpdatesUseTheConfiguredWindow()
{
    RandomComicPreferences preferences;
    QVERIFY(preferences.recentUpdateEnabled);
    QCOMPARE(preferences.recentUpdateDays, 3);
    QCOMPARE(preferences.recentUpdateMultiplier, 4.0);

    QCOMPARE(randomUpdateMultiplier(kNow, kNow, preferences), 4.0);
    QCOMPARE(randomUpdateMultiplier(kNow - 2 * kDay, kNow, preferences), 4.0);
    QCOMPARE(randomUpdateMultiplier(kNow - 3 * kDay, kNow, preferences), 4.0);
    QCOMPARE(randomUpdateMultiplier(kNow - 3 * kDay - 1, kNow, preferences), 1.0);
    QCOMPARE(randomUpdateMultiplier(0, kNow, preferences), 1.0);

    preferences.recentUpdateEnabled = false;
    QCOMPARE(randomUpdateMultiplier(kNow, kNow, preferences), 1.0);

    preferences.recentUpdateEnabled = true;
    preferences.recentUpdateDays = 1;
    QCOMPARE(randomUpdateMultiplier(kNow - kDay, kNow, preferences), 4.0);
    QCOMPARE(randomUpdateMultiplier(kNow - kDay - 1, kNow, preferences), 1.0);

    preferences.recentUpdateDays = 3;
    preferences.recentUpdateMultiplier = 7.5;
    QCOMPARE(randomUpdateMultiplier(kNow, kNow, preferences), 7.5);
}

void RandomComicTest::historyMultiplierDecaysFromTheNewestPick()
{
    RandomComicPreferences preferences;
    QCOMPARE(preferences.historyLimit, 1000);
    QCOMPARE(preferences.historyMinMultiplier, 0.10);

    // a missing or out-of-range rank is a comic outside the history
    QCOMPARE(randomHistoryMultiplier(-1, 3, preferences), 1.0);
    QCOMPARE(randomHistoryMultiplier(3, 3, preferences), 1.0);
    QCOMPARE(randomHistoryMultiplier(0, 0, preferences), 1.0);
    // one record has both ends of the range: it is the newest pick
    QCOMPARE(randomHistoryMultiplier(0, 1, preferences), 0.10);
    QCOMPARE(randomHistoryMultiplier(0, 3, preferences), 0.10);
    QVERIFY(qAbs(randomHistoryMultiplier(1, 3, preferences) - 0.55) < 1e-9);
    QCOMPARE(randomHistoryMultiplier(2, 3, preferences), 1.0);
    // fewer records than the limit still spread over the whole min..1 range
    QCOMPARE(randomHistoryMultiplier(0, 10, preferences), 0.10);
    QCOMPARE(randomHistoryMultiplier(9, 10, preferences), 1.0);

    preferences.historyMinMultiplier = 0.5;
    QCOMPARE(randomHistoryMultiplier(0, 2, preferences), 0.5);
    QCOMPARE(randomHistoryMultiplier(1, 2, preferences), 1.0);
    preferences.historyMinMultiplier = 2.0;
    QCOMPARE(randomHistoryMultiplier(0, 2, preferences), 1.0);
}

void RandomComicTest::randomHistoryRemembersPicksAndDropsTheOldest()
{
    removeHistoryFiles();
    const QString a = randomHistoryKeyForLibrary(1, 10);
    const QString b = randomHistoryKeyForLibrary(1, 11);
    const QString c = randomHistoryKeyForLibrary(1, 12);
    const QString d = randomHistoryKeyForLibrary(1, 13);
    QVERIFY(a != randomHistoryKeyForLibrary(2, 10));
    QVERIFY(randomHistoryKeyForFile(QStringLiteral("C:/tmp/a.cbz")).startsWith(QStringLiteral("F")));

    recordRandomComic(a, 3);
    recordRandomComic(b, 3);
    {
        const auto history = loadRandomComicHistory(3);
        QCOMPARE(history.count, 2);
        QCOMPARE(history.ranks.value(b), 0);
        QCOMPARE(history.ranks.value(a), 1);
        QCOMPARE(history.multiplier(b, RandomComicPreferences()), 0.10);
        QCOMPARE(history.multiplier(a, RandomComicPreferences()), 1.0);
    }
    // picking a again moves it to the front instead of taking a second slot
    recordRandomComic(a, 3);
    {
        const auto history = loadRandomComicHistory(3);
        QCOMPARE(history.count, 2);
        QCOMPARE(history.ranks.value(a), 0);
        QCOMPARE(history.ranks.value(b), 1);
    }
    recordRandomComic(c, 3);
    recordRandomComic(d, 3);
    {
        const auto history = loadRandomComicHistory(3);
        QCOMPARE(history.count, 3);
        QCOMPARE(history.ranks.value(d), 0);
        QCOMPARE(history.ranks.value(c), 1);
        QCOMPARE(history.ranks.value(a), 2);
        QVERIFY(!history.ranks.contains(b));
        QCOMPARE(history.multiplier(d, RandomComicPreferences()), 0.10);
        QVERIFY(qAbs(history.multiplier(c, RandomComicPreferences()) - 0.55) < 1e-9);
        QCOMPARE(history.multiplier(a, RandomComicPreferences()), 1.0);
    }
    // a smaller limit reads only the newest records
    {
        const auto history = loadRandomComicHistory(2);
        QCOMPARE(history.count, 2);
        QCOMPARE(history.ranks.value(d), 0);
        QCOMPARE(history.ranks.value(c), 1);
        QVERIFY(!history.ranks.contains(a));
    }
    // writing with a smaller limit trims the stored file
    recordRandomComic(b, 2);
    {
        const auto history = loadRandomComicHistory(10);
        QCOMPARE(history.count, 2);
        QCOMPARE(history.ranks.value(b), 0);
        QCOMPARE(history.ranks.value(d), 1);
    }
    removeHistoryFiles();
}

void RandomComicTest::aZeroHistoryLimitTurnsTheHistoryOff()
{
    removeHistoryFiles();
    const QString key = randomHistoryKeyForLibrary(1, 10);
    recordRandomComic(key, 10);
    QCOMPARE(loadRandomComicHistory(10).count, 1);

    QCOMPARE(loadRandomComicHistory(0).count, 0);
    QCOMPARE(loadRandomComicHistory(-1).count, 0);
    recordRandomComic(randomHistoryKeyForLibrary(1, 11), 0);
    const auto history = loadRandomComicHistory(10);
    QCOMPARE(history.count, 1);
    QCOMPARE(history.ranks.value(key), 0);

    RandomComicHistory empty;
    QCOMPARE(empty.multiplier(key, RandomComicPreferences()), 1.0);
    removeHistoryFiles();
}

void RandomComicTest::combinedWeightsMultiplyReadingUpdateAndHistory()
{
    const RandomComicPreferences preferences;
    const QList<Candidate> candidates {
        Candidate { 1, ComicRandomState::Unread, kNow, QStringLiteral("recent-unread") },
        Candidate { 2, ComicRandomState::Unread, kNow - 10 * kDay, QStringLiteral("old-unread") },
        Candidate { 3, ComicRandomState::Unread, kNow - 10 * kDay, QStringLiteral("old-history") },
        Candidate { 4, ComicRandomState::Read, kNow, QStringLiteral("recent-finished") },
    };
    RandomComicHistory history;
    history.ranks.insert(QStringLiteral("old-history"), 0);
    history.ranks.insert(QStringLiteral("recent-unread"), 2);
    history.count = 3;

    QRandomGenerator generator(20261217);
    QHash<int, int> counts;
    for (int draw = 0; draw < 12000; ++draw) {
        const auto picked = pickWeightedRandom(
                candidates, [](const Candidate &candidate) { return allowed(candidate, -1); },
                [&preferences, &history](const Candidate &candidate) {
                    return randomComicWeight(candidate.state, preferences) * randomUpdateMultiplier(candidate.added, kNow, preferences) * history.multiplier(candidate.historyKey, preferences);
                },
                preferences, generator);
        QVERIFY(picked.has_value());
        ++counts[picked->id];
    }

    // weights: recent unread 4 * 1.0 * 1.0 = 4.0; old unread 1.0 * 1.0 * 1.0 = 1.0;
    // old history 1.0 * 1.0 * 0.1 = 0.1; recent finished 0.02 * 4.0 * 1.0 = 0.08
    QVERIFY(counts.value(1) > counts.value(2));
    QVERIFY(counts.value(2) > counts.value(3));
    QVERIFY(counts.value(3) > counts.value(4));
    QVERIFY(counts.value(4) > 0);
}

void RandomComicTest::preferencesRoundTripThroughTheCommonSettings()
{
    RandomComicPreferences saved;
    saved.mode = RandomComicMode::Uniform;
    saved.unreadWeight = 2.5;
    saved.startedWeight = 0.75;
    saved.readWeight = 0.1;
    saved.recentUpdateEnabled = false;
    saved.recentUpdateDays = 9;
    saved.recentUpdateMultiplier = 2.25;
    saved.historyLimit = 2500;
    saved.historyMinMultiplier = 0.33;
    saveRandomComicPreferences(saved);

    const auto loaded = randomComicPreferences();
    QCOMPARE(loaded.mode, RandomComicMode::Uniform);
    QCOMPARE(loaded.unreadWeight, 2.5);
    QCOMPARE(loaded.startedWeight, 0.75);
    QCOMPARE(loaded.readWeight, 0.1);
    QCOMPARE(loaded.recentUpdateEnabled, false);
    QCOMPARE(loaded.recentUpdateDays, 9);
    QCOMPARE(loaded.recentUpdateMultiplier, 2.25);
    QCOMPARE(loaded.historyLimit, 2500);
    QCOMPARE(loaded.historyMinMultiplier, 0.33);
}

void RandomComicTest::savingOnlyTheChangedRandomPreferenceLeavesAnExternalWriteAlone()
{
    QFile::remove(YACReader::getCommonSettingsFilePath());
    RandomComicPreferences initial;
    initial.unreadWeight = 1.0;
    initial.startedWeight = 0.25;
    initial.readWeight = 0.02;
    initial.historyLimit = 1000;
    saveRandomComicPreferences(initial);

    const auto baseline = randomComicPreferences();

    // Another process (the reader's Options) writes while the library's Options
    // dialog is open. Its changes must not be rewritten by the library Save when
    // the library did not edit those fields.
    QSettings external(YACReader::getCommonSettingsFilePath(), QSettings::IniFormat);
    external.setValue(RANDOM_COMIC_RECENT_DAYS, 12);
    external.setValue(RANDOM_COMIC_UNREAD_WEIGHT, 2.0);
    external.sync();

    RandomComicPreferences changed = baseline;
    changed.mode = RandomComicMode::Uniform;
    saveRandomComicPreferences(changed, baseline);

    QSettings stored(YACReader::getCommonSettingsFilePath(), QSettings::IniFormat);
    QCOMPARE(stored.value(RANDOM_COMIC_MODE).toInt(), static_cast<int>(RandomComicMode::Uniform));
    QCOMPARE(stored.value(RANDOM_COMIC_RECENT_DAYS).toInt(), 12);
    QCOMPARE(stored.value(RANDOM_COMIC_UNREAD_WEIGHT).toDouble(), 2.0);
    QFile::remove(YACReader::getCommonSettingsFilePath());
}

void RandomComicTest::unusableStoredWeightsFallBackToTheDefaults()
{
    QSettings settings(YACReader::getCommonSettingsFilePath(), QSettings::IniFormat);
    settings.setValue(RANDOM_COMIC_MODE, 99);
    settings.setValue(RANDOM_COMIC_UNREAD_WEIGHT, -3.0);
    settings.setValue(RANDOM_COMIC_STARTED_WEIGHT, QStringLiteral("not a number"));
    settings.setValue(RANDOM_COMIC_READ_WEIGHT, 0.5);
    settings.setValue(RANDOM_COMIC_RECENT_ENABLED, false);
    settings.setValue(RANDOM_COMIC_RECENT_DAYS, 0);
    settings.setValue(RANDOM_COMIC_RECENT_MULTIPLIER, -2.0);
    settings.setValue(RANDOM_COMIC_HISTORY_LIMIT, -5);
    settings.setValue(RANDOM_COMIC_HISTORY_MIN_MULTIPLIER, 5.0);
    settings.sync();

    const auto loaded = randomComicPreferences();
    QCOMPARE(loaded.mode, RandomComicMode::Weighted);
    QCOMPARE(loaded.unreadWeight, 1.0);
    QCOMPARE(loaded.startedWeight, 0.25);
    QCOMPARE(loaded.readWeight, 0.5);
    QCOMPARE(loaded.recentUpdateEnabled, false);
    QCOMPARE(loaded.recentUpdateDays, 3);
    QCOMPARE(loaded.recentUpdateMultiplier, 4.0);
    QCOMPARE(loaded.historyLimit, 1000);
    QCOMPARE(loaded.historyMinMultiplier, 1.0);
}

QTEST_GUILESS_MAIN(RandomComicTest)

#include "main.moc"

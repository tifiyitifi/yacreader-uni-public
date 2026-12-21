// The common settings file is the one piece a fork build used to share with the official
// app: the migration reads a previous folder and fills a new one, and nothing else.

#include "yacreader_global.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QSettings>
#include <QTemporaryDir>
#include <QTest>

class SettingsMigrationTest : public QObject
{
    Q_OBJECT

private slots:
    void copiesTheCommonSettingsFile();
    void leavesTheSettingsTheForkAlreadyHas();
    void copiesThePluginFolder();
    void finishesAPartialPluginCopy();
    void aTruncatedPluginIsCopiedAgain();
    void aDeletedPluginIsNotCopiedBackAfterTheMigration();
    void doesNothingWithoutAPreviousInstall();
};

namespace {

bool writeFile(const QString &path, const QByteArray &content)
{
    QDir().mkpath(QFileInfo(path).absolutePath());
    QFile file(path);
    return file.open(QIODevice::WriteOnly) && file.write(content) == content.size();
}

QString settingsFile(const QString &folder)
{
    return QDir(folder).filePath(QStringLiteral("YACReaderCommon.ini"));
}

}

void SettingsMigrationTest::copiesTheCommonSettingsFile()
{
    QTemporaryDir root;
    QVERIFY(root.isValid());
    const auto previous = QDir(root.path()).filePath(QStringLiteral("previous"));
    const auto current = QDir(root.path()).filePath(QStringLiteral("current"));

    {
        QSettings settings(settingsFile(previous), QSettings::IniFormat);
        settings.setValue(QStringLiteral("DELETE_POLICY"), 1);
        settings.sync();
    }

    QVERIFY(YACReader::copyCommonSettings(previous, current));

    QSettings copied(settingsFile(current), QSettings::IniFormat);
    QCOMPARE(copied.value(QStringLiteral("DELETE_POLICY")).toInt(), 1);
    // the official app keeps reading its own copy
    QVERIFY(QFileInfo::exists(settingsFile(previous)));
}

void SettingsMigrationTest::leavesTheSettingsTheForkAlreadyHas()
{
    QTemporaryDir root;
    QVERIFY(root.isValid());
    const auto previous = QDir(root.path()).filePath(QStringLiteral("previous"));
    const auto current = QDir(root.path()).filePath(QStringLiteral("current"));

    {
        QSettings settings(settingsFile(previous), QSettings::IniFormat);
        settings.setValue(QStringLiteral("DELETE_POLICY"), 1);
        settings.sync();
    }
    {
        QSettings settings(settingsFile(current), QSettings::IniFormat);
        settings.setValue(QStringLiteral("DELETE_POLICY"), 0);
        settings.sync();
    }

    // The fork wrote its own file already: a later migration must not put the shared one back.
    QVERIFY(!YACReader::copyCommonSettings(previous, current));

    QSettings kept(settingsFile(current), QSettings::IniFormat);
    QCOMPARE(kept.value(QStringLiteral("DELETE_POLICY")).toInt(), 0);
}

void SettingsMigrationTest::copiesThePluginFolder()
{
    QTemporaryDir root;
    QVERIFY(root.isValid());
    const auto previous = QDir(root.path()).filePath(QStringLiteral("previous"));
    const auto current = QDir(root.path()).filePath(QStringLiteral("current"));

    QVERIFY(writeFile(QDir(previous).filePath(QStringLiteral("plugins/imageformats/reader.dll")), "plugin"));

    QVERIFY(YACReader::copyCommonSettings(previous, current));

    QFile copied(QDir(current).filePath(QStringLiteral("plugins/imageformats/reader.dll")));
    QVERIFY(copied.open(QIODevice::ReadOnly));
    QCOMPARE(copied.readAll(), QByteArray("plugin"));
}

void SettingsMigrationTest::finishesAPartialPluginCopy()
{
    QTemporaryDir root;
    QVERIFY(root.isValid());
    const auto previous = QDir(root.path()).filePath(QStringLiteral("previous"));
    const auto current = QDir(root.path()).filePath(QStringLiteral("current"));

    QVERIFY(writeFile(QDir(previous).filePath(QStringLiteral("plugins/imageformats/reader.dll")), "first"));
    QVERIFY(writeFile(QDir(previous).filePath(QStringLiteral("plugins/imageformats/second.dll")), "second"));
    // A first migration stopped after one file; the folder exists but is not complete.
    QVERIFY(writeFile(QDir(current).filePath(QStringLiteral("plugins/imageformats/reader.dll")), "first"));

    QVERIFY(YACReader::copyCommonSettings(previous, current));

    QFile second(QDir(current).filePath(QStringLiteral("plugins/imageformats/second.dll")));
    QVERIFY(second.open(QIODevice::ReadOnly));
    QCOMPARE(second.readAll(), QByteArray("second"));
}

void SettingsMigrationTest::aTruncatedPluginIsCopiedAgain()
{
    QTemporaryDir root;
    QVERIFY(root.isValid());
    const auto previous = QDir(root.path()).filePath(QStringLiteral("previous"));
    const auto current = QDir(root.path()).filePath(QStringLiteral("current"));

    QVERIFY(writeFile(QDir(previous).filePath(QStringLiteral("plugins/imageformats/reader.dll")), "complete"));
    // A first run stopped after writing half of the file.
    QVERIFY(writeFile(QDir(current).filePath(QStringLiteral("plugins/imageformats/reader.dll")), "part"));

    QVERIFY(YACReader::copyCommonSettings(previous, current));

    QFile copied(QDir(current).filePath(QStringLiteral("plugins/imageformats/reader.dll")));
    QVERIFY(copied.open(QIODevice::ReadOnly));
    QCOMPARE(copied.readAll(), QByteArray("complete"));
}

void SettingsMigrationTest::aDeletedPluginIsNotCopiedBackAfterTheMigration()
{
    QTemporaryDir root;
    QVERIFY(root.isValid());
    const auto previous = QDir(root.path()).filePath(QStringLiteral("previous"));
    const auto current = QDir(root.path()).filePath(QStringLiteral("current"));

    QVERIFY(writeFile(QDir(previous).filePath(QStringLiteral("plugins/imageformats/reader.dll")), "reader"));
    QVERIFY(writeFile(QDir(previous).filePath(QStringLiteral("plugins/imageformats/disabled.dll")), "disabled"));
    QVERIFY(YACReader::copyCommonSettings(previous, current));

    // The reader removed a plugin on purpose; the next start must not put it back.
    const auto currentPlugin = QDir(current).filePath(QStringLiteral("plugins/imageformats/disabled.dll"));
    QVERIFY(QFile::remove(currentPlugin));
    QVERIFY(!YACReader::copyCommonSettings(previous, current));
    QVERIFY(!QFileInfo::exists(currentPlugin));
    QVERIFY(QFileInfo::exists(QDir(current).filePath(QStringLiteral("plugins/imageformats/reader.dll"))));
}

void SettingsMigrationTest::doesNothingWithoutAPreviousInstall()
{
    QTemporaryDir root;
    QVERIFY(root.isValid());
    const auto previous = QDir(root.path()).filePath(QStringLiteral("previous"));
    const auto current = QDir(root.path()).filePath(QStringLiteral("current"));

    QVERIFY(!YACReader::copyCommonSettings(previous, current));
    QVERIFY(!QFileInfo::exists(settingsFile(current)));
}

QTEST_GUILESS_MAIN(SettingsMigrationTest)

#include "main.moc"

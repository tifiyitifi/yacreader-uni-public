#include "version.h"

#include <QRegularExpression>
#include <QString>
#include <QTest>

class VersionLabelTest : public QObject
{
    Q_OBJECT

private slots:
    void theVersionsArePlainSemanticVersions();
    void theDisplayVersionAppendsTheUpstreamVersion();
};

void VersionLabelTest::theVersionsArePlainSemanticVersions()
{
    const QRegularExpression plainVersion(QStringLiteral("^[0-9]+\\.[0-9]+\\.[0-9]+$"));
    QVERIFY(plainVersion.match(QString::fromLatin1(VERSION)).hasMatch());
    QVERIFY(plainVersion.match(QString::fromLatin1(YACREADER_UPSTREAM_VERSION)).hasMatch());
}

void VersionLabelTest::theDisplayVersionAppendsTheUpstreamVersion()
{
    const QString expected = QString::fromLatin1(VERSION) + QStringLiteral("-upstream-") + QString::fromLatin1(YACREADER_UPSTREAM_VERSION);
    QCOMPARE(QString::fromLatin1(YACREADER_DISPLAY_VERSION), expected);
}

QTEST_GUILESS_MAIN(VersionLabelTest)

#include "main.moc"

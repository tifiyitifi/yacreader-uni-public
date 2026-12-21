// OpenCC dictionary conversion: phrase matching, direction and kana guard.
#include "ocr_chinese_converter.h"

#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QTemporaryDir>
#include <QtTest>

using namespace Ocr;

class OcrChineseConverterTest : public QObject
{
    Q_OBJECT

private slots:
    void convertsSimplifiedToTraditional();
    void convertsTraditionalToSimplified();
    void preservesLineBreaksAndLatin();
    void detectsKana();
    void detectsJapanese();
    void offReturnsTheInput();
    void missingDictionariesFailCleanly();
};

static QString dictionaryDirectory()
{
    return QDir(QCoreApplication::applicationDirPath()).filePath(QStringLiteral("ocr/opencc"));
}

static bool dictionariesAvailable()
{
    const QDir directory(dictionaryDirectory());
    return QFileInfo::exists(directory.filePath(QStringLiteral("STCharacters.txt"))) && QFileInfo::exists(directory.filePath(QStringLiteral("STPhrases.txt"))) && QFileInfo::exists(directory.filePath(QStringLiteral("TSCharacters.txt"))) && QFileInfo::exists(directory.filePath(QStringLiteral("TSPhrases.txt")));
}

void OcrChineseConverterTest::convertsSimplifiedToTraditional()
{
    if (!dictionariesAvailable()) {
        QSKIP("OpenCC dictionaries were not copied next to the test");
    }

    ChineseConverter converter;
    QString error;
    QVERIFY2(converter.load(&error), qPrintable(error));

    QCOMPARE(converter.convert(QStringLiteral("后来他发现头发干了，里面只有一只表。这个软件支持简繁转换。"),
                               ChineseConversion::ToTraditional),
             QStringLiteral("後來他發現頭髮幹了，裏面只有一隻表。這個軟件支持簡繁轉換。"));
}

void OcrChineseConverterTest::convertsTraditionalToSimplified()
{
    if (!dictionariesAvailable()) {
        QSKIP("OpenCC dictionaries were not copied next to the test");
    }

    ChineseConverter converter;
    QString error;
    QVERIFY2(converter.load(&error), qPrintable(error));

    QCOMPARE(converter.convert(QStringLiteral("後來他發現頭髮乾了，裡面只有一隻錶。這個軟件支持簡繁轉換。"),
                               ChineseConversion::ToSimplified),
             QStringLiteral("后来他发现头发干了，里面只有一只表。这个软件支持简繁转换。"));
}

void OcrChineseConverterTest::preservesLineBreaksAndLatin()
{
    if (!dictionariesAvailable()) {
        QSKIP("OpenCC dictionaries were not copied next to the test");
    }

    ChineseConverter converter;
    QString error;
    QVERIFY2(converter.load(&error), qPrintable(error));

    const QString source = QStringLiteral("第一行 软件\nsecond line 123\n最後一行");
    const QString converted = converter.convert(source, ChineseConversion::ToTraditional);
    QCOMPARE(converted.count(QLatin1Char('\n')), 2);
    QVERIFY(converted.contains(QStringLiteral("軟件")));
    QVERIFY(converted.contains(QStringLiteral("second line 123")));
    QVERIFY(converted.contains(QStringLiteral("最後一行")));
}

void OcrChineseConverterTest::detectsKana()
{
    QVERIFY(ChineseConverter::containsKana(QStringLiteral("これは日本語です")));
    QVERIFY(ChineseConverter::containsKana(QStringLiteral("カタカナ")));
    QVERIFY(ChineseConverter::containsKana(QStringLiteral("ｶﾀｶﾅ")));
    QVERIFY(!ChineseConverter::containsKana(QStringLiteral("这是中文")));
    QVERIFY(!ChineseConverter::containsKana(QStringLiteral("This is English")));
}

void OcrChineseConverterTest::detectsJapanese()
{
    // A Chinese page with one Japanese sound effect is still Chinese: the old
    // any-kana test would have frozen the whole conversion on that one `は`.
    QVERIFY(!ChineseConverter::looksJapanese(QStringLiteral("啊嗯…變得這麼硬 已經沒有那麼緊張了吧 は")));
    QVERIFY(!ChineseConverter::looksJapanese(QStringLiteral("已經沒有那麼緊張了吧 は")));

    // A quarter of the Han characters is where a text starts reading as
    // Japanese; `これは学校です` has 5 kana for 2 Han.
    QVERIFY(ChineseConverter::looksJapanese(QStringLiteral("これは学校です")));
    QVERIFY(ChineseConverter::looksJapanese(QStringLiteral("はッ")));
    QVERIFY(ChineseConverter::looksJapanese(QStringLiteral("ひらがな")));

    // No kana means Chinese; Latin and an empty text are not Japanese either.
    QVERIFY(!ChineseConverter::looksJapanese(QStringLiteral("这是中文")));
    QVERIFY(!ChineseConverter::looksJapanese(QStringLiteral("This is English")));
    QVERIFY(!ChineseConverter::looksJapanese(QString()));
}

void OcrChineseConverterTest::offReturnsTheInput()
{
    ChineseConverter converter;
    const QString text = QStringLiteral("软件");
    QCOMPARE(converter.convert(text, ChineseConversion::Off), text);
}

void OcrChineseConverterTest::missingDictionariesFailCleanly()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());

    ChineseConverter converter(directory.path());
    QString error;
    QVERIFY(!converter.load(&error));
    QVERIFY(!error.isEmpty());
    QCOMPARE(converter.convert(QStringLiteral("软件"), ChineseConversion::ToTraditional),
             QStringLiteral("软件"));
}

QTEST_GUILESS_MAIN(OcrChineseConverterTest)

#include "main.moc"

#include "ocr_filename_template.h"

#include <QDir>
#include <QFile>
#include <QTemporaryDir>
#include <QTest>

using namespace Ocr;

namespace {

FileNameContext baseContext()
{
    FileNameContext context;
    context.comic = QStringLiteral("示例漫画");
    context.text = QStringLiteral("示例文字");
    context.page = QStringLiteral("012");
    context.language = QStringLiteral("zh");
    context.orientation = QStringLiteral("vertical");
    context.dateTime = QDateTime(QDate(2026, 11, 7), QTime(12, 34, 56));
    return context;
}

} // namespace

class OcrFilenameTemplateTest : public QObject
{
    Q_OBJECT

private slots:
    void defaultPatternRendersComicPageAndText();
    void optionalSegmentsDisappearWhenEmpty();
    void nestedOptionalSegmentsResolveFromInside();
    void illegalCharactersBecomeFullWidth();
    void reservedWindowsNameGetsAnUnderscore();
    void textIsLimitedToFiftyCodepoints();
    void subdirectoriesAreKept();
    void conflictAddsANumber();
    void emptyTextDoesNotLeaveATrailingSeparator();
    void emptyTemplateFallsBackToDefault();
    void longPathIsReportedBeforeShortening();
    void automaticLanguageAndDirectionRenderEmpty();
    void emptyLanguageTakesItsSeparatorWithIt();
    void onlyTheExtensionFallsBackToTheOcrPlaceholder();
    void titleFallsBackToTheComicName();
    void pageAliasMatchesThePaddedPage();
    void datetimeIsCompact();
    void unknownTagsStayLiteralAndAreReported();
};

void OcrFilenameTemplateTest::defaultPatternRendersComicPageAndText()
{
    const FileNameResult result = FileNameTemplate().render(baseContext(), QStringLiteral("C:/out"));
    QVERIFY(result.valid);
    QCOMPARE(result.relativePath, QStringLiteral("示例漫画_p012_示例文字.png"));
    QCOMPARE(result.absolutePath, QStringLiteral("C:/out/示例漫画_p012_示例文字.png"));
}

void OcrFilenameTemplateTest::optionalSegmentsDisappearWhenEmpty()
{
    FileNameTemplate name(QStringLiteral("[{series} - {number}] {comic}_p{page}_{text}.png"));
    FileNameContext context = baseContext();
    context.metadata.insert(QStringLiteral("series"), QString());
    context.metadata.insert(QStringLiteral("number"), QString());

    QCOMPARE(name.render(context, QStringLiteral("C:/out")).relativePath,
             QStringLiteral("示例漫画_p012_示例文字.png"));

    context.metadata.insert(QStringLiteral("series"), QStringLiteral("Series"));
    context.metadata.insert(QStringLiteral("number"), QStringLiteral("7"));
    QCOMPARE(name.render(context, QStringLiteral("C:/out")).relativePath,
             QStringLiteral("Series - 7 示例漫画_p012_示例文字.png"));
}

void OcrFilenameTemplateTest::nestedOptionalSegmentsResolveFromInside()
{
    FileNameTemplate name(QStringLiteral("[[{series}] - [{number}]] {comic}.png"));
    FileNameContext context = baseContext();
    context.metadata.insert(QStringLiteral("series"), QStringLiteral("Series"));
    context.metadata.insert(QStringLiteral("number"), QString());
    QCOMPARE(name.render(context, QStringLiteral("C:/out")).relativePath,
             QStringLiteral("Series 示例漫画.png"));

    context.metadata.insert(QStringLiteral("series"), QString());
    QCOMPARE(name.render(context, QStringLiteral("C:/out")).relativePath,
             QStringLiteral("示例漫画.png"));
}

void OcrFilenameTemplateTest::illegalCharactersBecomeFullWidth()
{
    FileNameContext context = baseContext();
    context.comic = QStringLiteral("a:b?c\"d<e>f*g|h~i\\j/k");
    const QString rendered = FileNameTemplate().render(context, QStringLiteral("C:/out")).relativePath;
    QVERIFY(rendered.contains(QChar(0xFF1A))); // ：
    QVERIFY(rendered.contains(QChar(0xFF1F))); // ？
    QVERIFY(rendered.contains(QChar(0xFF02))); // ＂
    QVERIFY(rendered.contains(QChar(0xFF1C))); // ＜
    QVERIFY(rendered.contains(QChar(0xFF1E))); // ＞
    QVERIFY(rendered.contains(QChar(0xFF0A))); // ＊
    QVERIFY(rendered.contains(QChar(0xFF5C))); // ｜
    QVERIFY(rendered.contains(QChar(0xFF5E))); // ～
    QVERIFY(rendered.contains(QChar(0xFF3C))); // ＼
    QVERIFY(rendered.contains(QChar(0xFF0F))); // ／
}

void OcrFilenameTemplateTest::reservedWindowsNameGetsAnUnderscore()
{
    FileNameContext context = baseContext();
    context.comic = QStringLiteral("CON");
    QCOMPARE(FileNameTemplate(QStringLiteral("{comic}.png"))
                     .render(context, QStringLiteral("C:/out"))
                     .relativePath,
             QStringLiteral("_CON.png"));
}

void OcrFilenameTemplateTest::textIsLimitedToFiftyCodepoints()
{
    FileNameContext context = baseContext();
    context.text = QStringLiteral("字").repeated(60);
    const QString rendered = FileNameTemplate().render(context, QStringLiteral("C:/out")).relativePath;
    QVERIFY(rendered.contains(QStringLiteral("字").repeated(50)));
    QVERIFY(!rendered.contains(QStringLiteral("字").repeated(51)));
}

void OcrFilenameTemplateTest::subdirectoriesAreKept()
{
    FileNameTemplate name(QStringLiteral("{comic}/{page}/{text}.png"));
    const FileNameResult result = name.render(baseContext(), QStringLiteral("C:/out"));
    QCOMPARE(result.relativePath, QStringLiteral("示例漫画/012/示例文字.png"));
}

void OcrFilenameTemplateTest::conflictAddsANumber()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const QString first = directory.filePath(QStringLiteral("name.png"));
    QFile file(first);
    QVERIFY(file.open(QIODevice::WriteOnly));
    file.close();
    const QString second = directory.filePath(QStringLiteral("name_2.png"));
    QFile secondFile(second);
    QVERIFY(secondFile.open(QIODevice::WriteOnly));
    secondFile.close();

    QCOMPARE(FileNameTemplate::nextAvailablePath(first, false),
             directory.filePath(QStringLiteral("name_3.png")));
    QCOMPARE(FileNameTemplate::nextAvailablePath(first, true), first);
}

void OcrFilenameTemplateTest::emptyTextDoesNotLeaveATrailingSeparator()
{
    FileNameContext context = baseContext();
    context.text.clear();
    QCOMPARE(FileNameTemplate().render(context, QStringLiteral("C:/out")).relativePath,
             QStringLiteral("示例漫画_p012.png"));
}

void OcrFilenameTemplateTest::emptyTemplateFallsBackToDefault()
{
    FileNameTemplate name { QString() };
    QCOMPARE(name.pattern(), FileNameTemplate::defaultPattern());
    QVERIFY(name.render(baseContext(), QStringLiteral("C:/out")).valid);
}

void OcrFilenameTemplateTest::longPathIsReportedBeforeShortening()
{
    const FileNameTemplate name;
    const FileNameResult normal = name.render(baseContext(), QStringLiteral("C:/out"));
    QVERIFY(normal.valid);
    QVERIFY(!normal.overPathLimit);
    QCOMPARE(normal.maxPathLength, FileNameTemplate::maxPathLength());
    QCOMPARE(normal.pathLength, normal.absolutePath.size());

    const QString longDirectory = QStringLiteral("C:/") + QStringLiteral("a").repeated(300);
    const FileNameResult longResult = name.render(baseContext(), longDirectory);
    QVERIFY(longResult.valid);
    QVERIFY(longResult.overPathLimit);
    QVERIFY(longResult.pathLength > longResult.maxPathLength);
    // The reported length is the one before the last component was shortened,
    // which is what makes the panel's "X characters over" hint meaningful.
    QCOMPARE(longResult.pathLength, longDirectory.size() + 1 + normal.relativePath.size());
    QCOMPARE(longResult.pathLength - longResult.maxPathLength,
             longDirectory.size() + 1 + normal.relativePath.size() - normal.maxPathLength);
    QVERIFY(longResult.relativePath.endsWith(QStringLiteral(".png")));
}

void OcrFilenameTemplateTest::automaticLanguageAndDirectionRenderEmpty()
{
    FileNameTemplate name(QStringLiteral("{comic}_p{page}[_{lang}][_{orientation}]_{text}.png"));
    FileNameContext context = baseContext();
    context.language = QStringLiteral("auto");
    context.orientation = QStringLiteral("auto");

    // "Auto" means the user did not choose: the optional segments disappear
    // instead of leaving a literal "auto" in the name.
    QCOMPARE(name.render(context, QStringLiteral("C:/out")).relativePath,
             QStringLiteral("示例漫画_p012_示例文字.png"));

    context.language = QStringLiteral("zh-Hant");
    context.orientation = QStringLiteral("horizontal");
    QCOMPARE(name.render(context, QStringLiteral("C:/out")).relativePath,
             QStringLiteral("示例漫画_p012_zh-Hant_horizontal_示例文字.png"));
}

void OcrFilenameTemplateTest::emptyLanguageTakesItsSeparatorWithIt()
{
    FileNameTemplate name(QStringLiteral("{comic}_{lang}_{text}.png"));
    FileNameContext context = baseContext();
    context.language = QStringLiteral("auto");

    // A bare tag (no optional segment) must not leave `comic__text.png`.
    QCOMPARE(name.render(context, QStringLiteral("C:/out")).relativePath,
             QStringLiteral("示例漫画_示例文字.png"));
}

void OcrFilenameTemplateTest::onlyTheExtensionFallsBackToTheOcrPlaceholder()
{
    FileNameContext context = baseContext();
    context.language = QStringLiteral("auto");
    QCOMPARE(FileNameTemplate(QStringLiteral("{lang}.png")).render(context, QStringLiteral("C:/out")).relativePath,
             QStringLiteral("ocr.png"));
}

void OcrFilenameTemplateTest::titleFallsBackToTheComicName()
{
    FileNameContext context = baseContext();
    context.metadata.insert(QStringLiteral("title"), QString());

    QCOMPARE(FileNameTemplate(QStringLiteral("{title}.png")).render(context, QStringLiteral("C:/out")).relativePath,
             QStringLiteral("示例漫画.png"));

    context.metadata.insert(QStringLiteral("title"), QStringLiteral("Volume 1"));
    QCOMPARE(FileNameTemplate(QStringLiteral("{title}.png")).render(context, QStringLiteral("C:/out")).relativePath,
             QStringLiteral("Volume 1.png"));
}

void OcrFilenameTemplateTest::pageAliasMatchesThePaddedPage()
{
    const QString withPage = FileNameTemplate(QStringLiteral("{comic}_p{page}.png"))
                                     .render(baseContext(), QStringLiteral("C:/out"))
                                     .relativePath;
    const QString withAlias = FileNameTemplate(QStringLiteral("{comic}_p{p}.png"))
                                      .render(baseContext(), QStringLiteral("C:/out"))
                                      .relativePath;
    QCOMPARE(withAlias, withPage);
    QCOMPARE(withAlias, QStringLiteral("示例漫画_p012.png"));
}

void OcrFilenameTemplateTest::datetimeIsCompact()
{
    QCOMPARE(FileNameTemplate(QStringLiteral("{datetime}.png"))
                     .render(baseContext(), QStringLiteral("C:/out"))
                     .relativePath,
             QStringLiteral("20261107_123456.png"));
}

void OcrFilenameTemplateTest::unknownTagsStayLiteralAndAreReported()
{
    const FileNameResult result = FileNameTemplate(QStringLiteral("{comic}_{titel}_{text}.png"))
                                          .render(baseContext(), QStringLiteral("C:/out"));
    QVERIFY(result.valid);
    // A typo stays in the name, and the separator before it is kept too: only a
    // known tag with an empty value removes one.
    QCOMPARE(result.relativePath, QStringLiteral("示例漫画_{titel}_示例文字.png"));
    QCOMPARE(result.unknownTags, QStringList { QStringLiteral("titel") });

    FileNameContext noMetadata = baseContext();
    QCOMPARE(FileNameTemplate(QStringLiteral("{genre}.png")).render(noMetadata, QStringLiteral("C:/out")).relativePath,
             QStringLiteral("{genre}.png"));
}

QTEST_GUILESS_MAIN(OcrFilenameTemplateTest)

#include "main.moc"

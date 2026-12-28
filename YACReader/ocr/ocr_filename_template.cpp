#include "ocr_filename_template.h"

#include <QDir>
#include <QFileInfo>
#include <QStringList>
#include <QtGlobal>

#include <utility>

namespace Ocr {
namespace {

constexpr int MaxTextCodepoints = 50;

QString leftCodePoints(const QString &value, int count)
{
    QString result;
    int codepoints = 0;
    for (int index = 0; index < value.size() && codepoints < count; ++index) {
        const QChar character = value.at(index);
        result.append(character);
        if (!character.isHighSurrogate()) {
            ++codepoints;
        }
    }
    return result;
}

YACReader::FileNameTemplate::Options templateOptions(int maxPathLength)
{
    YACReader::FileNameTemplate::Options options;
    options.extension = QStringLiteral(".png");
    options.fallbackStem = QStringLiteral("ocr");
    options.maxPathLength = maxPathLength;
    return options;
}

} // namespace

FileNameTemplate::FileNameTemplate(QString pattern, bool balanceLength, int maxPathLength)
    : engine(pattern.trimmed().isEmpty() ? defaultPattern() : std::move(pattern), templateOptions(maxPathLength)),
      balance(balanceLength),
      pathLimit(maxPathLength)
{
}

QString FileNameTemplate::defaultPattern()
{
    return QStringLiteral("{comic}_p{page}_{text}.png");
}

int FileNameTemplate::maxPathLength()
{
    return YACReader::FileNameTemplate::maxPathLength();
}

QString FileNameTemplate::pattern() const
{
    return engine.pattern();
}

void FileNameTemplate::setPattern(const QString &pattern)
{
    engine.setPattern(pattern.trimmed().isEmpty() ? defaultPattern() : pattern);
}

FileNameResult FileNameTemplate::render(const FileNameContext &context, const QString &outputDirectory) const
{
    QHash<QString, QString> values;
    values.insert(QStringLiteral("comic"), context.comic.simplified());
    values.insert(QStringLiteral("text"), leftCodePoints(context.text.simplified(), MaxTextCodepoints));
    values.insert(QStringLiteral("page"), context.page);
    values.insert(QStringLiteral("p"), context.page);
    // "Auto" is not a value the reader can write into a name: it means the user
    // did not choose. Rendering it as empty is what makes [_lang] disappear
    // instead of producing a literal "auto". The worker still receives "auto".
    const bool languageIsAuto = context.language.compare(QStringLiteral("auto"), Qt::CaseInsensitive) == 0;
    const bool orientationIsAuto = context.orientation.isEmpty() || context.orientation.compare(QStringLiteral("auto"), Qt::CaseInsensitive) == 0;
    values.insert(QStringLiteral("lang"), languageIsAuto ? QString() : context.language);
    values.insert(QStringLiteral("orientation"), orientationIsAuto ? QString() : context.orientation);
    values.insert(QStringLiteral("date"), context.dateTime.toString(QStringLiteral("yyyyMMdd")));
    values.insert(QStringLiteral("time"), context.dateTime.toString(QStringLiteral("HHmmss")));
    values.insert(QStringLiteral("datetime"), context.dateTime.toString(QStringLiteral("yyyyMMdd_HHmmss")));
    values.insert(QStringLiteral("index"), QString::number(context.index));
    for (auto it = context.metadata.cbegin(); it != context.metadata.cend(); ++it) {
        values.insert(it.key().toLower(), it.value().simplified());
    }
    // Metadata is merged after the fixed tags and overwrites an empty title, so
    // the fallback has to happen here, not in the fixed table above.
    if (values.value(QStringLiteral("title")).trimmed().isEmpty()) {
        values.insert(QStringLiteral("title"), values.value(QStringLiteral("comic")));
    }

    YACReader::FileNameTemplate::Options renderOptions = templateOptions(pathLimit);
    renderOptions.balanceLength = balance;
    // The comic name and the metadata give way first; {text} is the part that
    // tells one capture from another and is shortened only when nothing else is
    // left (N36).
    static const QStringList fixedTags = {
        QStringLiteral("page"), QStringLiteral("p"), QStringLiteral("index"),
        QStringLiteral("lang"), QStringLiteral("orientation"), QStringLiteral("date"),
        QStringLiteral("time"), QStringLiteral("datetime"), QStringLiteral("text")
    };
    renderOptions.balanceTags = { QStringLiteral("comic"), QStringLiteral("title") };
    for (auto it = context.metadata.cbegin(); it != context.metadata.cend(); ++it) {
        const QString key = it.key().toLower();
        if (!fixedTags.contains(key) && !renderOptions.balanceTags.contains(key)) {
            renderOptions.balanceTags.append(key);
        }
    }
    renderOptions.balanceFallbackTags = { QStringLiteral("text") };

    const YACReader::FileNameTemplate renderer(engine.pattern(), renderOptions);
    return renderer.render(values, outputDirectory);
}

QString FileNameTemplate::sanitizeComponent(const QString &value, bool keepExtension)
{
    return YACReader::FileNameTemplate::sanitizeComponent(value, keepExtension);
}

QString FileNameTemplate::nextAvailablePath(const QString &path, bool overwrite)
{
    return YACReader::FileNameTemplate::nextAvailablePath(path, overwrite);
}

} // namespace Ocr

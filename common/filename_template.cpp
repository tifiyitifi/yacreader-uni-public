#include "filename_template.h"

#include <QDir>
#include <QFileInfo>
#include <QStringList>
#include <QtGlobal>

#include <utility>

namespace YACReader {
namespace {

bool isSeparator(const QChar character)
{
    return character.isSpace() || character == QLatin1Char('-') || character == QLatin1Char('_') || character == QLatin1Char(',') || character == QLatin1Char('&') || character == QLatin1Char('#');
}

bool hasContent(const QString &value)
{
    for (const QChar character : value) {
        if (!isSeparator(character)) {
            return true;
        }
    }
    return false;
}

QString escapeForComponent(const QString &value)
{
    QString escaped;
    escaped.reserve(value.size());
    for (const QChar character : value) {
        if (character.category() == QChar::Other_Control || character.category() == QChar::Other_Format) {
            continue;
        }
        switch (character.unicode()) {
        case '\\':
            escaped.append(QChar(0xFF3C)); // ＼
            break;
        case '/':
            escaped.append(QChar(0xFF0F)); // ／
            break;
        case ':':
            escaped.append(QChar(0xFF1A)); // ：
            break;
        case '?':
            escaped.append(QChar(0xFF1F)); // ？
            break;
        case '"':
            escaped.append(QChar(0xFF02)); // ＂
            break;
        case '<':
            escaped.append(QChar(0xFF1C)); // ＜
            break;
        case '>':
            escaped.append(QChar(0xFF1E)); // ＞
            break;
        case '*':
            escaped.append(QChar(0xFF0A)); // ＊
            break;
        case '|':
            escaped.append(QChar(0xFF5C)); // ｜
            break;
        case '~':
            escaped.append(QChar(0xFF5E)); // ～
            break;
        default:
            escaped.append(character);
            break;
        }
    }
    return escaped;
}

QString shortenComponent(const QString &component, int maxLength, bool keepExtension)
{
    if (component.size() <= maxLength || maxLength <= 1) {
        return component;
    }

    QString suffix;
    if (keepExtension) {
        const int dot = component.lastIndexOf(QLatin1Char('.'));
        if (dot > 0 && dot > component.size() - 8) {
            suffix = component.mid(dot);
        }
    }
    const int stemLength = qMax(0, maxLength - suffix.size() - 1);
    return component.left(stemLength) + QChar(0x2026) + suffix; // …
}

bool isReservedName(const QString &component)
{
    QString base = component;
    const int dot = base.indexOf(QLatin1Char('.'));
    if (dot >= 0) {
        base = base.left(dot);
    }
    base = base.toUpper();

    static const QStringList reserved = {
        QStringLiteral("CON"), QStringLiteral("PRN"), QStringLiteral("AUX"), QStringLiteral("NUL"),
        QStringLiteral("COM1"), QStringLiteral("COM2"), QStringLiteral("COM3"), QStringLiteral("COM4"),
        QStringLiteral("COM5"), QStringLiteral("COM6"), QStringLiteral("COM7"), QStringLiteral("COM8"),
        QStringLiteral("COM9"), QStringLiteral("LPT1"), QStringLiteral("LPT2"), QStringLiteral("LPT3"),
        QStringLiteral("LPT4"), QStringLiteral("LPT5"), QStringLiteral("LPT6"), QStringLiteral("LPT7"),
        QStringLiteral("LPT8"), QStringLiteral("LPT9")
    };
    return reserved.contains(base);
}

struct Resolved {
    QString text;
    bool content = false;
};

Resolved resolveRange(const QString &input, int &position, const QHash<QString, QString> &values,
                      QChar terminator, QStringList &unknownTags);

Resolved resolveOptional(const QString &input, int &position, const QHash<QString, QString> &values,
                         QStringList &unknownTags)
{
    ++position; // '['
    Resolved inner = resolveRange(input, position, values, QLatin1Char(']'), unknownTags);
    if (!inner.content) {
        return { QString(), false };
    }
    // Drop the separators a nested segment left dangling at the end, and the
    // spaces used for layout at the start, but keep a separator the user wrote
    // in front of a value: [_{lang}] has to become `_zh`, not `zh`.
    int begin = 0;
    while (begin < inner.text.size() && inner.text.at(begin).isSpace()) {
        ++begin;
    }
    int end = inner.text.size();
    while (end > begin && isSeparator(inner.text.at(end - 1))) {
        --end;
    }
    inner.text = inner.text.mid(begin, end - begin);
    return inner;
}

Resolved resolveRange(const QString &input, int &position, const QHash<QString, QString> &values,
                      QChar terminator, QStringList &unknownTags)
{
    Resolved resolved;
    while (position < input.size()) {
        const QChar character = input.at(position);
        if (!terminator.isNull() && character == terminator) {
            ++position;
            break;
        }
        if (character == QLatin1Char('[')) {
            Resolved optional = resolveOptional(input, position, values, unknownTags);
            if (optional.content) {
                resolved.text += optional.text;
                resolved.content = true;
            }
            continue;
        }
        if (character == QLatin1Char('{')) {
            const int close = input.indexOf(QLatin1Char('}'), position + 1);
            if (close < 0) {
                resolved.text += character;
                ++position;
                continue;
            }
            const QString key = input.mid(position + 1, close - position - 1).trimmed().toLower();
            const auto value = values.constFind(key);
            if (value == values.cend()) {
                // Unknown tag: keep it as written so the typo survives into the
                // preview, and count it as content so an optional segment that
                // wraps it is not silently dropped.
                resolved.text += escapeForComponent(input.mid(position, close - position + 1));
                resolved.content = true;
                if (!unknownTags.contains(key)) {
                    unknownTags.append(key);
                }
                position = close + 1;
                continue;
            }
            if (value.value().isEmpty() && !resolved.text.isEmpty() && isSeparator(resolved.text.at(resolved.text.size() - 1))) {
                // An empty value takes the separator in front of it with it, so
                // `{comic}_{lang}_{text}` becomes `comic_text`, not `comic__text`.
                resolved.text.chop(1);
            }
            resolved.text += escapeForComponent(value.value());
            if (hasContent(value.value())) {
                resolved.content = true;
            }
            position = close + 1;
            continue;
        }

        resolved.text += character;
        if (!isSeparator(character)) {
            resolved.content = true;
        }
        ++position;
    }
    return resolved;
}

QString cleanTrailingSeparators(const QString &component, const QString &fallbackStem)
{
    const int dot = component.lastIndexOf(QLatin1Char('.'));
    const bool hasExtension = dot > 0;
    const QString stem = hasExtension ? component.left(dot) : component;
    const QString suffix = hasExtension ? component.mid(dot) : QString();

    int end = stem.size();
    while (end > 0 && isSeparator(stem.at(end - 1))) {
        --end;
    }
    const QString cleanedStem = end > 0 ? stem.left(end) : fallbackStem;
    return cleanedStem + suffix;
}

QString stripEdgeDots(const QString &value)
{
    QString result = value;
    if (result.startsWith(QLatin1Char('.'))) {
        result.replace(0, 1, QChar(0xFF0E)); // ．
    }
    if (result.endsWith(QLatin1Char('.'))) {
        result.replace(result.size() - 1, 1, QChar(0xFF0E)); // ．
    }
    return result;
}

} // namespace

FileNameTemplate::FileNameTemplate(QString pattern, Options options)
    : templateText(std::move(pattern)), settings(std::move(options))
{
}

int FileNameTemplate::maxPathLength()
{
    return Options().maxPathLength;
}

QString FileNameTemplate::pattern() const
{
    return templateText;
}

void FileNameTemplate::setPattern(const QString &pattern)
{
    templateText = pattern;
}

const FileNameTemplate::Options &FileNameTemplate::options() const
{
    return settings;
}

FileNameResult FileNameTemplate::render(const QHash<QString, QString> &values, const QString &outputDirectory) const
{
    FileNameResult result;
    result.maxPathLength = settings.maxPathLength;

    if (templateText.trimmed().isEmpty()) {
        result.error = QStringLiteral("the filename template is empty");
        return result;
    }

    int position = 0;
    const QString resolved = resolveRange(templateText, position, values, QChar(), result.unknownTags).text;
    if (resolved.trimmed().isEmpty()) {
        result.error = QStringLiteral("the filename template is empty");
        return result;
    }

    QStringList rawComponents = resolved.split(QLatin1Char('/'), Qt::KeepEmptyParts);
    QStringList components;
    components.reserve(rawComponents.size());
    for (const QString &raw : rawComponents) {
        QString component = raw.trimmed();
        component = escapeForComponent(component);
        // Only the extension survived (`{lang}.png` with an automatic language):
        // there is no stem left, so fall through to the fallback stem below
        // instead of creating a hidden file named `.png`.
        if (!settings.extension.isEmpty() && component.compare(settings.extension, Qt::CaseInsensitive) == 0) {
            continue;
        }
        component = stripEdgeDots(component);
        if (component.isEmpty()) {
            continue;
        }
        if (isReservedName(component)) {
            component.prepend(QLatin1Char('_'));
        }
        components.append(component);
    }

    if (components.isEmpty()) {
        if (settings.fallbackStem.isEmpty()) {
            result.error = QStringLiteral("the filename template resolves to nothing");
            return result;
        }
        components.append(settings.fallbackStem);
    }

    // An empty last value (or an empty optional tail) must not leave a dangling
    // separator before the extension: comic_p001_.png becomes comic_p001.png.
    components.last() = cleanTrailingSeparators(components.last(), settings.fallbackStem);
    if (!settings.extension.isEmpty() && !components.last().endsWith(settings.extension, Qt::CaseInsensitive)) {
        components.last() += settings.extension;
    }
    for (int index = 0; index < components.size(); ++index) {
        components[index] = shortenComponent(
                components.at(index), settings.maxComponentLength, index == components.size() - 1);
    }

    QString relative = components.join(QLatin1Char('/'));
    // Measure the path before the shortening below: the shortened name still
    // renders, but the caller reports the real length and refuses to save so the
    // user can fix the template instead of silently getting a cut name.
    const int directoryPrefix = outputDirectory.isEmpty() ? 0 : outputDirectory.size() + 1;
    result.pathLength = directoryPrefix + relative.size();
    result.overPathLimit = result.pathLength > settings.maxPathLength;
    const int maxRelative = qMax(32, settings.maxPathLength - outputDirectory.size() - 1);
    if (relative.size() > maxRelative) {
        const int prefixLength = relative.size() - components.last().size();
        const int roomForLast = qMax(12, maxRelative - prefixLength);
        components.last() = shortenComponent(components.last(), roomForLast, true);
        relative = components.join(QLatin1Char('/'));
    }

    result.relativePath = relative;
    result.absolutePath = QDir(outputDirectory).filePath(relative);
    result.valid = true;
    return result;
}

QString FileNameTemplate::sanitizeComponent(const QString &value, bool keepExtension, int maxLength)
{
    QString component = escapeForComponent(value).trimmed();
    component = stripEdgeDots(component);
    if (component.isEmpty()) {
        return component;
    }
    if (isReservedName(component)) {
        component.prepend(QLatin1Char('_'));
    }
    return shortenComponent(component, maxLength, keepExtension);
}

QString FileNameTemplate::nextAvailablePath(const QString &path, bool overwrite)
{
    if (overwrite || !QFileInfo::exists(path)) {
        return path;
    }

    const QFileInfo info(path);
    const QString directory = info.absolutePath();
    const QString base = info.completeBaseName();
    const QString suffix = info.suffix();
    for (int index = 2; index < 100000; ++index) {
        const QString candidate = QDir(directory).filePath(
                suffix.isEmpty()
                        ? QStringLiteral("%1_%2").arg(base).arg(index)
                        : QStringLiteral("%1_%2.%3").arg(base).arg(index).arg(suffix));
        if (!QFileInfo::exists(candidate)) {
            return candidate;
        }
    }
    return path;
}

} // namespace YACReader

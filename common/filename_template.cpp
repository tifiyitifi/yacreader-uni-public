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

// Shortens a value in the middle so both its beginning and its end survive. A
// comic name often ends with the volume number or the title's distinctive tail,
// and the beginning is what a list of captures is scanned by (N36). The result
// is never longer than maxLength UTF-16 units and never splits a surrogate pair.
QString shortenMiddle(const QString &value, int maxLength)
{
    if (value.size() <= maxLength || maxLength <= 0) {
        return maxLength <= 0 ? QString() : value;
    }
    if (maxLength == 1) {
        return QString(QChar(0x2026));
    }

    const int available = maxLength - 1;
    int prefixLength = (available + 1) / 2;
    int suffixLength = available - prefixLength;

    if (prefixLength > 0 && prefixLength < value.size() && value.at(prefixLength - 1).isHighSurrogate() && value.at(prefixLength).isLowSurrogate()) {
        --prefixLength;
    }
    int suffixStart = value.size() - suffixLength;
    if (suffixLength > 0 && suffixStart > 0 && suffixStart < value.size() && value.at(suffixStart - 1).isHighSurrogate() && value.at(suffixStart).isLowSurrogate()) {
        ++suffixStart;
    }
    const int prefixEnd = qMax(0, prefixLength);
    const int suffixLengthNow = qMax(0, value.size() - suffixStart);
    return value.left(prefixEnd) + QChar(0x2026) + value.mid(suffixStart, suffixLengthNow);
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

    const auto assemble = [&](const QHash<QString, QString> &valueSet) -> QStringList {
        int pos = 0;
        QStringList ignored;
        const QString text = resolveRange(templateText, pos, valueSet, QChar(), ignored).text;
        if (text.trimmed().isEmpty()) {
            return { };
        }

        const QStringList rawComponents = text.split(QLatin1Char('/'), Qt::KeepEmptyParts);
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
                return { };
            }
            components.append(settings.fallbackStem);
        }

        // An empty last value (or an empty optional tail) must not leave a dangling
        // separator before the extension: comic_p001_.png becomes comic_p001.png.
        components.last() = cleanTrailingSeparators(components.last(), settings.fallbackStem);
        if (!settings.extension.isEmpty() && !components.last().endsWith(settings.extension, Qt::CaseInsensitive)) {
            components.last() += settings.extension;
        }
        return components;
    };

    const auto renderLegacy = [&](QStringList components) -> FileNameResult {
        FileNameResult legacy = result;
        legacy.overPathLimit = false;
        legacy.shortened = false;
        for (int index = 0; index < components.size(); ++index) {
            components[index] = shortenComponent(
                    components.at(index), settings.maxComponentLength, index == components.size() - 1);
        }

        QString relative = components.join(QLatin1Char('/'));
        const int directoryPrefix = outputDirectory.isEmpty() ? 0 : outputDirectory.size() + 1;
        legacy.pathLength = directoryPrefix + relative.size();
        legacy.overPathLimit = legacy.pathLength > settings.maxPathLength;
        const int maxRelative = qMax(32, settings.maxPathLength - outputDirectory.size() - 1);
        if (relative.size() > maxRelative) {
            const int prefixLength = relative.size() - components.last().size();
            const int roomForLast = qMax(12, maxRelative - prefixLength);
            components.last() = shortenComponent(components.last(), roomForLast, true);
            relative = components.join(QLatin1Char('/'));
        }

        legacy.relativePath = relative;
        legacy.absolutePath = QDir(outputDirectory).filePath(relative);
        legacy.valid = true;
        return legacy;
    };

    const QStringList originalComponents = assemble(values);
    if (originalComponents.isEmpty()) {
        result.error = QStringLiteral("the filename template resolves to nothing");
        return result;
    }

    if (!settings.balanceLength) {
        return renderLegacy(originalComponents);
    }

    const int directoryPrefix = outputDirectory.isEmpty() ? 0 : outputDirectory.size() + 1;
    const int budget = settings.maxPathLength - directoryPrefix;
    const int hardComponentLength = 255; // NTFS component ceiling, in UTF-16 units
    const auto fitsComponents = [&](const QStringList &components) {
        if (components.isEmpty() || budget <= 0) {
            return false;
        }
        const int relativeLength = components.join(QLatin1Char('/')).size();
        if (relativeLength > budget) {
            return false;
        }
        for (const QString &component : components) {
            if (component.size() > hardComponentLength) {
                return false;
            }
        }
        return true;
    };

    const int originalRelativeLength = originalComponents.join(QLatin1Char('/')).size();
    const int originalPathLength = directoryPrefix + originalRelativeLength;
    if (fitsComponents(originalComponents)) {
        result.pathLength = originalPathLength;
        result.overPathLimit = false;
        result.shortened = false;
        result.relativePath = originalComponents.join(QLatin1Char('/'));
        result.absolutePath = QDir(outputDirectory).filePath(result.relativePath);
        result.valid = true;
        return result;
    }

    if (budget > 0) {
        QStringList allBalanceTags = settings.balanceTags;
        for (const QString &tag : settings.balanceFallbackTags) {
            if (!allBalanceTags.contains(tag)) {
                allBalanceTags.append(tag);
            }
        }

        const auto capValues = [&](const QHash<QString, QString> &base, const QStringList &tags, int cap) {
            QHash<QString, QString> capped = base;
            for (const QString &tag : tags) {
                auto it = capped.find(tag);
                if (it != capped.end()) {
                    it.value() = shortenMiddle(it.value(), cap);
                }
            }
            return capped;
        };

        const auto minimalCap = [&](const QHash<QString, QString> &base, const QStringList &tags, auto &&accept) -> int {
            if (tags.isEmpty()) {
                return -1;
            }
            int maxLength = 0;
            for (const QString &tag : tags) {
                maxLength = qMax(maxLength, base.value(tag).size());
            }
            if (maxLength <= 1) {
                return -1;
            }
            if (!accept(capValues(base, tags, 1))) {
                return -1;
            }
            // A larger cap keeps more of every value. Find the largest cap
            // whose result still fits.
            int low = 1;
            int high = maxLength;
            while (low < high) {
                const int middle = low + (high - low + 1) / 2;
                if (accept(capValues(base, tags, middle))) {
                    low = middle;
                } else {
                    high = middle - 1;
                }
            }
            return low;
        };

        // A tag counts as being in a component when clearing its value changes
        // that component. Comparing directories and the leaf separately keeps a
        // leaf tag out of the directory budget and vice versa.
        const auto tagsUsedInDirectories = [&](const QHash<QString, QString> &base, const QStringList &candidates) {
            const QStringList baseComponents = assemble(base);
            const int dirCount = baseComponents.size() - 1;
            QStringList used;
            if (dirCount <= 0) {
                return used;
            }
            for (const QString &tag : candidates) {
                if (!base.contains(tag) || base.value(tag).isEmpty()) {
                    continue;
                }
                QHash<QString, QString> cleared = base;
                cleared[tag].clear();
                const QStringList components = assemble(cleared);
                bool differs = components.size() != baseComponents.size();
                if (!differs) {
                    for (int index = 0; index < dirCount; ++index) {
                        if (components.at(index) != baseComponents.at(index)) {
                            differs = true;
                            break;
                        }
                    }
                }
                if (differs) {
                    used.append(tag);
                }
            }
            return used;
        };

        const auto tagsUsedInLeaf = [&](const QHash<QString, QString> &base, const QStringList &candidates) {
            const QStringList baseComponents = assemble(base);
            const QString baseLeaf = baseComponents.isEmpty() ? QString() : baseComponents.last();
            QStringList used;
            for (const QString &tag : candidates) {
                if (!base.contains(tag) || base.value(tag).isEmpty()) {
                    continue;
                }
                QHash<QString, QString> cleared = base;
                cleared[tag].clear();
                const QStringList components = assemble(cleared);
                const QString leaf = components.isEmpty() ? QString() : components.last();
                if (leaf != baseLeaf) {
                    used.append(tag);
                }
            }
            return used;
        };

        QHash<QString, QString> current = values;
        bool balancePossible = true;
        const int dirCount = originalComponents.size() - 1;

        if (dirCount > 0) {
            // The directory gets a fixed share calculated from its own values,
            // never from the leaf the current page happens to produce: one comic
            // must always land in one directory even when captures differ in text
            // or page number (N37). 100 leaves room for 50 code points of text,
            // the page and the separators around them.
            const int leafReserve = qMin(100, qMax(12, budget / 2));
            const int dirBudget = budget - dirCount - leafReserve;
            const auto directoriesFit = [&](const QHash<QString, QString> &candidate) {
                const QStringList components = assemble(candidate);
                if (components.size() != originalComponents.size()) {
                    return false;
                }
                int total = 0;
                for (int index = 0; index < dirCount; ++index) {
                    if (components.at(index).size() > hardComponentLength) {
                        return false;
                    }
                    total += components.at(index).size();
                }
                return total <= dirBudget;
            };
            if (dirBudget < 0 || !directoriesFit(current)) {
                const QStringList dirTags = tagsUsedInDirectories(current, allBalanceTags);
                const int cap = minimalCap(current, dirTags, directoriesFit);
                if (cap >= 0) {
                    current = capValues(current, dirTags, cap);
                } else {
                    balancePossible = false;
                }
            }
        }

        const auto wholeFits = [&](const QHash<QString, QString> &candidate) {
            return fitsComponents(assemble(candidate));
        };

        if (balancePossible && !wholeFits(current)) {
            const QStringList leafTags = tagsUsedInLeaf(current, settings.balanceTags);
            const int cap = minimalCap(current, leafTags, wholeFits);
            if (cap >= 0) {
                current = capValues(current, leafTags, cap);
            } else if (!leafTags.isEmpty()) {
                current = capValues(current, leafTags, 1);
            }
        }

        if (balancePossible && !wholeFits(current)) {
            const QStringList fallbackTags = tagsUsedInLeaf(current, settings.balanceFallbackTags);
            const int cap = minimalCap(current, fallbackTags, wholeFits);
            if (cap >= 0) {
                current = capValues(current, fallbackTags, cap);
            } else if (!fallbackTags.isEmpty()) {
                current = capValues(current, fallbackTags, 1);
            }
        }

        if (balancePossible && wholeFits(current)) {
            const QStringList components = assemble(current);
            result.relativePath = components.join(QLatin1Char('/'));
            result.absolutePath = QDir(outputDirectory).filePath(result.relativePath);
            result.pathLength = originalPathLength;
            result.overPathLimit = false;
            result.shortened = true;
            result.valid = true;
            return result;
        }
    }

    // The folder alone or a literal in the template leaves no room to fit:
    // report it over the limit exactly like the switch-off path does.
    return renderLegacy(originalComponents);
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

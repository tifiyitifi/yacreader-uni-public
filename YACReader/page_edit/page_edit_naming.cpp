#include "page_edit_naming.h"

#include <QDateTime>
#include <QDir>
#include <QFileInfo>
#include <QRegularExpression>

namespace YACReader {
namespace PageEdit {
namespace {

// `foo-edit-3` is the third copy of `foo`, not a book of its own: editing it
// again has to produce `foo-edit-4`.
QString withoutEditSuffix(const QString &name)
{
    static const QRegularExpression suffix(QStringLiteral("^(.*)-edit-[0-9]+$"),
                                           QRegularExpression::CaseInsensitiveOption);
    const QRegularExpressionMatch match = suffix.match(name);
    if (match.hasMatch() && !match.captured(1).isEmpty()) {
        return match.captured(1);
    }
    return name;
}

} // namespace

QString defaultNamePattern()
{
    return QStringLiteral("{name}-edit-{index}");
}

NameOutcome renderName(const NameRequest &request)
{
    NameOutcome outcome;

    const QFileInfo source(request.sourcePath);
    const QString suffix = request.outputSuffix.isEmpty() ? source.suffix() : request.outputSuffix;
    if (suffix.isEmpty()) {
        outcome.error = QStringLiteral("the source has no extension to inherit");
        return outcome;
    }

    const QString pattern = request.pattern.trimmed().isEmpty() ? defaultNamePattern() : request.pattern;
    const bool hasIndex = pattern.contains(QStringLiteral("{index}"), Qt::CaseInsensitive);

    QHash<QString, QString> values;
    for (auto it = request.metadata.cbegin(); it != request.metadata.cend(); ++it) {
        values.insert(it.key().toLower(), it.value().simplified());
    }
    const QString baseName = hasIndex ? withoutEditSuffix(source.completeBaseName()) : source.completeBaseName();
    values.insert(QStringLiteral("name"), baseName.simplified());
    values.insert(QStringLiteral("pages"), QString::number(request.totalPages));
    values.insert(QStringLiteral("kept"), QString::number(qMax(0, request.totalPages - request.removedPages)));
    values.insert(QStringLiteral("removed"), QString::number(request.removedPages));

    const QDateTime now = QDateTime::currentDateTime();
    values.insert(QStringLiteral("date"), now.toString(QStringLiteral("yyyyMMdd")));
    values.insert(QStringLiteral("time"), now.toString(QStringLiteral("HHmmss")));
    values.insert(QStringLiteral("datetime"), now.toString(QStringLiteral("yyyyMMdd_HHmmss")));

    FileNameTemplate::Options options;
    options.extension = QLatin1Char('.') + suffix;
    options.fallbackStem = baseName.simplified();

    const FileNameTemplate engine(pattern, options);

    auto renderAt = [&](int index) {
        values.insert(QStringLiteral("index"), QString::number(index));
        return engine.render(values, request.directory);
    };

    if (!hasIndex) {
        const FileNameResult result = renderAt(1);
        if (!result.valid) {
            outcome.error = result.error;
            return outcome;
        }
        outcome.index = 1;
        outcome.relativePath = result.relativePath;
        // A template without {index} asks for one exact name. The first time it
        // is free; afterwards the shared suffix rule keeps the file beside it
        // instead of overwriting it.
        outcome.path = FileNameTemplate::nextAvailablePath(result.absolutePath, false);
        outcome.unknownTags = result.unknownTags;
        outcome.overPathLimit = result.overPathLimit;
        outcome.valid = true;
        return outcome;
    }

    for (int index = 1; index < 10000; ++index) {
        const FileNameResult result = renderAt(index);
        if (!result.valid) {
            outcome.error = result.error;
            return outcome;
        }
        outcome.index = index;
        outcome.relativePath = result.relativePath;
        outcome.path = result.absolutePath;
        outcome.unknownTags = result.unknownTags;
        outcome.overPathLimit = result.overPathLimit;
        if (!QFileInfo::exists(result.absolutePath)) {
            outcome.valid = true;
            return outcome;
        }
    }

    outcome.error = QStringLiteral("no free number under 10000");
    return outcome;
}

} // namespace PageEdit
} // namespace YACReader

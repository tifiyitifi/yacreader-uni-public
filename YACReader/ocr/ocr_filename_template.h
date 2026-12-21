#ifndef OCR_FILENAME_TEMPLATE_H
#define OCR_FILENAME_TEMPLATE_H

#include "filename_template.h"

#include <QDateTime>
#include <QHash>
#include <QString>
#include <QStringList>

namespace Ocr {

struct FileNameContext {
    QString comic;
    QString text;
    QString page;
    QString language;
    QString orientation;
    QDateTime dateTime = QDateTime::currentDateTime();
    QHash<QString, QString> metadata;
    int index = 1;
};

using FileNameResult = YACReader::FileNameResult;

// Fills the shared template engine with the tags a capture page has. The
// syntax and sanitizing rules live in YACReader::FileNameTemplate.
class FileNameTemplate
{
public:
    explicit FileNameTemplate(QString pattern = defaultPattern());

    static QString defaultPattern();
    static int maxPathLength();
    QString pattern() const;
    void setPattern(const QString &pattern);

    FileNameResult render(const FileNameContext &context, const QString &outputDirectory) const;

    // Escapes one path component. `keepExtension` preserves the `.png` suffix
    // when the component is shortened.
    static QString sanitizeComponent(const QString &value, bool keepExtension = false);

    // `_2`, `_3`, ... before the suffix; `overwrite` returns the path unchanged.
    static QString nextAvailablePath(const QString &path, bool overwrite);

private:
    YACReader::FileNameTemplate engine;
};

} // namespace Ocr

#endif // OCR_FILENAME_TEMPLATE_H
